#!/usr/bin/env python3
"""Run redis-benchmark across server options and workload settings; no third-party Python packages."""
import argparse
import csv
import hashlib
import itertools
import json
import math
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import time
from types import SimpleNamespace

from reclamation_bench import ROOT, Client, encode, positive, start_server, stop_server

COMMANDS = ['ping', 'set', 'get', 'get-miss', 'exists', 'del', 'del-miss', 'type', 'ttl',
            'zadd', 'zscore', 'zrank', 'zrange']
SUITES = {
    'basic': ['ping', 'set', 'get', 'exists', 'del'],
    'sorted-set': ['zadd', 'zscore', 'zrank', 'zrange'],
    'all': COMMANDS,
}


def select_commands(suites, commands):
    """Combine explicit suites/custom commands; use basic only when neither is supplied."""
    if suites is None and commands is None:
        suites = ['basic']
    selected = [command for suite in (suites or []) for command in SUITES[suite]]
    return list(dict.fromkeys(selected + (commands or [])))


class RESPClient(Client):
    def read(self):
        line = self.reader.readline()
        if not line.endswith(b'\r\n'):
            raise RuntimeError('Incomplete response')
        kind, body = line[:1], line[1:-2]
        if kind == b'-':
            raise RuntimeError('Server error: ' + body.decode(errors='replace'))
        if kind == b'+':
            return body
        if kind == b':':
            return int(body)
        if kind == b'$':
            size = int(body)
            if size == -1:
                return None
            data = self.reader.read(size + 2)
            if len(data) != size + 2 or data[-2:] != b'\r\n':
                raise RuntimeError('Incomplete bulk response')
            return data[:-2]
        if kind == b'*':
            return [self.read() for _ in range(int(body))]
        raise RuntimeError('Unexpected response')

    def call(self, args):
        self.peer.sendall(encode(args))
        return self.read()

    def batch(self, commands):
        self.peer.sendall(b''.join(encode(args) for args in commands))
        return [self.read() for _ in commands]


def prepare(client, count, size, command):
    for offset in range(0, count, 128):
        args = [[b'SET', ('bench:%012d' % i).encode(), b'x' * size]
                for i in range(offset, min(count, offset + 128))]
        if any(reply != b'OK' for reply in client.batch(args)):
            raise RuntimeError('SET preload failed')
    if command.startswith('z'):
        for offset in range(0, count, 256):
            args = [b'ZADD', b'bench:zset']
            for i in range(offset, min(count, offset + 256)):
                args.extend([str(i).encode(), ('member:%012d' % i).encode()])
            client.call(args)
        if client.call([b'ZCARD', b'bench:zset']) != count:
            raise RuntimeError('SortedSet preload failed')


def workload(name, size):
    return {
        'ping': ['PING'],
        'set': ['SET', 'bench:__rand_int__', 'x' * size],
        'get': ['GET', 'bench:__rand_int__'],
        'get-miss': ['GET', 'missing:__rand_int__'],
        'exists': ['EXISTS', 'bench:__rand_int__'],
        'del': ['DEL', 'bench:__rand_int__'],
        'del-miss': ['DEL', 'missing:__rand_int__'],
        'type': ['TYPE', 'bench:__rand_int__'],
        'ttl': ['TTL', 'bench:__rand_int__'],
        'zadd': ['ZADD', 'bench:zset', '__rand_int__', 'member:__rand_int__'],
        'zscore': ['ZSCORE', 'bench:zset', 'member:__rand_int__'],
        'zrank': ['ZRANK', 'bench:zset', 'member:__rand_int__'],
        'zrange': ['ZRANGE', 'bench:zset', '0', '9'],
    }[name]


def measure(options, binary, case, directory, index):
    backend, mode, workers, capacity, clients, pipeline, size, command, repeat = case
    label = '%04d-%s-%s-%s' % (index, backend, mode, command)
    settings = SimpleNamespace(backend=backend, workers=workers, queue_capacity=capacity)
    row = dict(backend=backend, reclaim=mode, workers=workers if mode == 'async' else 0,
               queue_capacity=capacity if mode == 'async' else 0, clients=clients,
               pipeline=pipeline, value_bytes=size, command=command, repeat=repeat,
               requests=options.requests, keyspace=options.keyspace)
    print('%s: c=%d P=%d bytes=%d repeat=%d' % (label, clients, pipeline, size, repeat), flush=True)
    with (directory / (label + '.server.log')).open('w') as log:
        server, port = start_server(settings, mode, log)
        client = None
        try:
            client = RESPClient(port)
            prepare(client, options.keyspace, size, command)
            # Warm transport/dispatch outside the timed run; do not mutate the prepared keys.
            for _ in range(100):
                if client.call([b'PING']) != b'PONG':
                    raise RuntimeError('Warmup failed')
            args = workload(command, size)
            # Check the reply type/value before handing load generation to the official tool.
            probe = [arg.replace('__rand_int__', '000000000000').encode() for arg in args]
            reply = client.call(probe)
            expected = {'ping': b'PONG', 'set': b'OK', 'get': b'x' * size,
                        'get-miss': None, 'exists': 1, 'del': 1, 'del-miss': 0,
                        'type': b'string', 'ttl': -1, 'zadd': 0, 'zscore': b'0', 'zrank': 0}
            if command != 'zrange' and reply != expected[command]:
                raise RuntimeError('Workload probe failed: %r' % (reply,))
            if command == 'zrange' and (not isinstance(reply, list) or len(reply) != min(10, options.keyspace)):
                raise RuntimeError('ZRANGE probe failed')
            if command == 'del':
                client.call([b'SET', b'bench:000000000000', b'x' * size])
            cli = [binary, '-h', '127.0.0.1', '-p', str(port), '-c', str(clients),
                   '-n', str(options.requests), '-P', str(pipeline), '-r', str(options.keyspace),
                   '-d', str(size), '-e'] + args
            result = subprocess.run(cli, capture_output=True, text=True, timeout=options.timeout)
            raw = result.stdout + '\n' + result.stderr
            output = directory / (label + '.benchmark.txt')
            output.write_text(raw)
            if result.returncode or re.search(r'(?im)(?:\bERR\b|\bWRONGTYPE\b|\berror\b)', raw):
                raise RuntimeError('redis-benchmark failed; inspect ' + str(output))
            rates = re.findall(r'([\d.]+|inf) requests per second', raw, re.IGNORECASE)
            if not rates:
                raise RuntimeError('Throughput missing; inspect ' + str(output))
            rate = float(rates[-1])
            row.update(requests_per_second=rate if math.isfinite(rate) else None, raw_output=output.name)
            if not math.isfinite(rate):
                row['throughput_note'] = 'Below tool clock resolution; increase --requests'
            if command == 'del':
                remaining = 0
                for offset in range(0, options.keyspace, 128):
                    remaining += sum(client.batch([[b'EXISTS', ('bench:%012d' % i).encode()]
                        for i in range(offset, min(options.keyspace, offset + 128))]))
                row['actual_deletions'] = options.keyspace - remaining
                row['delete_hit_ratio'] = (options.keyspace - remaining) / options.requests
            print('  %s requests/s' % (row['requests_per_second'] if math.isfinite(rate)
                                        else 'unresolved (increase --requests)'), flush=True)
            return row
        finally:
            if client:
                client.close()
            stop_server(server)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--benchmark', default='redis-benchmark')
    parser.add_argument('--backends', nargs='+', choices=['hash', 'map'], default=['hash', 'map'])
    parser.add_argument('--reclaim', nargs='+', choices=['sync', 'async'], default=['sync', 'async'])
    for name, default in [('workers', [1]), ('queue-capacities', [1024]),
                          ('clients', [50]), ('pipelines', [1]), ('sizes', [64])]:
        parser.add_argument('--' + name, nargs='+', type=positive, default=default)
    parser.add_argument('--suite', nargs='+', choices=list(SUITES),
                        help='Benchmark sets; defaults to basic when no commands are selected')
    parser.add_argument('--commands', nargs='+', choices=COMMANDS,
                        help='Custom scenarios; alone replaces the default, with --suite adds to it')
    parser.add_argument('--requests', type=positive, default=10000)
    parser.add_argument('--keyspace', type=positive, default=1000)
    parser.add_argument('--repeats', type=positive, default=3)
    parser.add_argument('--timeout', type=positive, default=120)
    parser.add_argument('--output', type=Path, default=ROOT / 'build/bench/server-results')
    options = parser.parse_args()
    options.commands = select_commands(options.suite, options.commands)
    binary = shutil.which(options.benchmark)
    if not binary:
        parser.error('redis-benchmark not found; use --benchmark /path/to/redis-benchmark')
    directory = options.output / time.strftime('%Y%m%dT%H%M%SZ', time.gmtime())
    directory.mkdir(parents=True, exist_ok=False)
    config = {k: str(v) if isinstance(v, Path) else v for k, v in vars(options).items()}
    metadata = dict(config=config, platform=platform.platform(), cpu_count=os.cpu_count(),
                    benchmark_binary=binary, benchmark_sha256=hashlib.sha256(Path(binary).read_bytes()).hexdigest(),
                    compiler=(ROOT / 'build/bench/compiler.txt').read_text(),
                    flags='-std=c++17 -O2 -DNDEBUG -pthread',
                    revision=subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
                    worktree_status=subprocess.check_output(['git', 'status', '--short'], cwd=ROOT, text=True))
    rows = []
    def save():
        (directory / 'results.json').write_text(json.dumps(dict(metadata=metadata, runs=rows), indent=2) + '\n')
        if rows:
            fields = list(dict.fromkeys(key for row in rows for key in row))
            with (directory / 'summary.csv').open('w', newline='') as output:
                writer = csv.DictWriter(output, fieldnames=fields)
                writer.writeheader()
                writer.writerows(rows)
    save()
    base = []
    for backend, mode in itertools.product(options.backends, options.reclaim):
        pools = itertools.product(options.workers, options.queue_capacities) if mode == 'async' else [(1, 1024)]
        for workers, capacity in pools:
            for clients, pipeline, size, command in itertools.product(
                    options.clients, options.pipelines, options.sizes, options.commands):
                # Only these workloads access or replace the prepared string payload.
                if command not in ('set', 'get', 'del') and size != options.sizes[0]:
                    continue
                base.append((backend, mode, workers, capacity, clients, pipeline, size, command))
    print('Results: %s; %d runs' % (directory, len(base) * options.repeats), flush=True)
    try:
        for repeat in range(1, options.repeats + 1):
            for case in (base if repeat % 2 else list(reversed(base))):
                rows.append(measure(options, binary, case + (repeat,), directory, len(rows) + 1))
                save()
    except (Exception, KeyboardInterrupt) as error:
        metadata['error'] = str(error) or 'Interrupted'
        save()
        print('Benchmark failed: %s; results: %s' % (error, directory), file=sys.stderr)
        return 1
    print('Saved summary.csv, results.json and full latency output: %s' % directory)
    return 0


if __name__ == '__main__':
    sys.exit(main())
