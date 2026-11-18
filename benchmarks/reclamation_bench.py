#!/usr/bin/env python3
"""Compare reclamation modes using owned local servers and a storage-level drain benchmark."""
import argparse
import datetime
import json
import math
import os
from pathlib import Path
import platform
import socket
import subprocess
import sys
import threading
import time

ROOT = Path(__file__).resolve().parent.parent


def positive(text):
    value = int(text)
    if value < 1:
        raise argparse.ArgumentTypeError('Expected a positive integer')
    return value


def encode(args):
    return b'*%d\r\n' % len(args) + b''.join(
        b'$%d\r\n' % len(arg) + arg + b'\r\n' for arg in args)


class Client:
    def __init__(self, port):
        self.peer = socket.create_connection(('127.0.0.1', port), timeout=30)
        self.peer.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.reader = self.peer.makefile('rb')

    def call(self, args):
        self.peer.sendall(encode(args))
        line = self.reader.readline(65537)
        if not line.endswith(b'\r\n'):
            raise RuntimeError('Incomplete RESP response: %r' % line[:100])
        if line.startswith(b'+'):
            return line[1:-2]
        if line.startswith(b':'):
            return int(line[1:-2])
        raise RuntimeError('Unexpected RESP response: %r' % line[:100])

    def close(self):
        self.reader.close()
        self.peer.close()


def stats(samples):
    ordered = sorted(samples)
    def percentile(p):
        return ordered[max(0, math.ceil(len(ordered) * p) - 1)] / 1e6
    return dict(count=len(ordered), p50_ms=percentile(.5), p95_ms=percentile(.95),
                p99_ms=percentile(.99), max_ms=ordered[-1] / 1e6) if ordered else None


def start_server(options, mode, log):
    # Let the OS pick a port; a startup race fails instead of attaching to an existing server.
    with socket.socket() as probe:
        probe.bind(('127.0.0.1', 0))
        port = probe.getsockname()[1]
    command = [str(ROOT / 'build/bench/kv_server'), str(port), options.backend,
               '--reclaim', mode, '--workers', str(options.workers),
               '--queue-capacity', str(options.queue_capacity)]
    process = subprocess.Popen(command, stdout=log, stderr=log,
                               env=dict(os.environ, MINIREDIS_TRACE='0'))
    try:
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            if process.poll() is not None:
                raise RuntimeError('Server exited at startup; inspect its log')
            try:
                client = Client(port)
            except OSError:
                time.sleep(.02)
                continue
            try:
                if client.call([b'PING']) != b'PONG':
                    raise RuntimeError('Startup PING failed')
            finally:
                client.close()
            # Check bind failure before publishing the selected endpoint.
            time.sleep(.02)
            if process.poll() is not None:
                raise RuntimeError('Server exited at startup; inspect its log')
            return process, port
        raise RuntimeError('Server startup timed out')
    except BaseException:
        stop_server(process)
        raise


def stop_server(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def network_run(options, mode, operation, log):
    process, port = start_server(options, mode, log)
    workload = None
    stop = threading.Event()
    measure = threading.Event()
    ready = threading.Event()
    ping_samples, errors = [], []

    def ping_loop():
        client = None
        try:
            client = Client(port)
            if client.call([b'PING']) != b'PONG':
                raise RuntimeError('PING warmup failed')
            ready.set()
            while not stop.is_set():
                start = time.perf_counter_ns()
                # Include a PING when its interval overlaps the workload window.
                overlaps = measure.is_set()
                if client.call([b'PING']) != b'PONG':
                    raise RuntimeError('PING response mismatch')
                end = time.perf_counter_ns()
                if overlaps or measure.is_set():
                    ping_samples.append(end - start)
        except Exception as error:
            errors.append(str(error))
            ready.set()
        finally:
            if client:
                client.close()

    thread = None
    try:
        workload = Client(port)
        keys = [b'bench:' + str(i).encode() for i in range(options.keys)]
        print('  preload: %d keys x %d members' % (options.keys, options.members), flush=True)
        # Stay below the server's 1024-argument limit: 2 + 2*256 arguments per ZADD.
        for key in keys:
            for offset in range(0, options.members, 256):
                args = [b'ZADD', key]
                for j in range(offset, min(offset + 256, options.members)):
                    token = str(j).encode()
                    args.extend((token, token))
                if workload.call(args) != (len(args) - 2) // 2:
                    raise RuntimeError('ZADD count mismatch')
            if workload.call([b'ZCARD', key]) != options.members:
                raise RuntimeError('Dataset cardinality mismatch')
        # Warm both transport and execution paths outside the measured window.
        for _ in range(50):
            if workload.call([b'PING']) != b'PONG':
                raise RuntimeError('Warmup failed')
        thread = threading.Thread(target=ping_loop, daemon=True)
        thread.start()
        if not ready.wait(5) or errors:
            raise RuntimeError('PING observer startup failed: %r' % errors)
        samples = []
        measure.set()
        start = time.perf_counter_ns()
        for key in keys:
            before = time.perf_counter_ns()
            response = workload.call([b'DEL', key] if operation == 'del' else [b'SET', key, b'x'])
            samples.append(time.perf_counter_ns() - before)
            if response != (1 if operation == 'del' else b'OK'):
                raise RuntimeError('Mutation response mismatch')
        elapsed = time.perf_counter_ns() - start
        measure.clear()
        stop.set()
        thread.join(35)
        if thread.is_alive() or errors:
            raise RuntimeError('PING observer failed: %r' % errors)
        return dict(command_ns=samples, command=stats(samples), ping_ns=ping_samples,
                    ping=stats(ping_samples), response_window_ns=elapsed)
    finally:
        measure.clear()
        stop.set()
        if workload:
            workload.close()
        # Network results measure response latency, not background drain or graceful shutdown.
        stop_server(process)
        if thread:
            thread.join(35)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--keys', type=positive, default=16)
    parser.add_argument('--members', type=positive, default=20000)
    parser.add_argument('--repeats', type=positive, default=3)
    parser.add_argument('--workers', type=positive, default=1)
    parser.add_argument('--queue-capacity', type=positive, default=1024)
    parser.add_argument('--backend', choices=['hash', 'map'], default='hash')
    parser.add_argument('--operation', choices=['del', 'set', 'both'], default='both')
    parser.add_argument('--output', type=Path, default=ROOT / 'build/bench/results')
    options = parser.parse_args()
    stamp = datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%S.%fZ')
    directory = options.output / stamp
    directory.mkdir(parents=True, exist_ok=False)
    metadata = dict(config={k: str(v) if isinstance(v, Path) else v for k, v in vars(options).items()},
                    platform=platform.platform(), python=sys.version, cpu_count=os.cpu_count(),
                    build_flags='-std=c++17 -O2 -DNDEBUG -pthread', timestamp_utc=stamp,
                    compiler=(ROOT / 'build/bench/compiler.txt').read_text())
    for label, command in [('revision', ['git', 'rev-parse', 'HEAD']),
                           ('worktree_status', ['git', 'status', '--short'])]:
        metadata[label] = subprocess.check_output(command, cwd=ROOT, text=True).strip()
    records = []
    result_file = directory / 'results.json'
    def save():
        result_file.write_text(json.dumps(dict(metadata=metadata, runs=records), indent=2) + '\n')
    save()
    print('Results: %s' % directory, flush=True)
    operations = ['del', 'set'] if options.operation == 'both' else [options.operation]
    try:
        for repeat in range(options.repeats):
            # Alternate order to reduce a consistent warm-cache/thermal advantage.
            modes = ['sync', 'async'] if repeat % 2 == 0 else ['async', 'sync']
            for operation in operations:
                for mode in modes:
                    print('[%d/%d] %s %s' % (repeat + 1, options.repeats, mode, operation), flush=True)
                    log_path = directory / ('%d-%s-%s.log' % (repeat + 1, operation, mode))
                    with log_path.open('w') as log:
                        network = network_run(options, mode, operation, log)
                    command = [str(ROOT / 'build/bench/reclamation_bench'), mode, options.backend,
                               operation, str(options.keys), str(options.members),
                               str(options.workers), str(options.queue_capacity)]
                    storage = json.loads(subprocess.check_output(command, text=True))
                    records.append(dict(repeat=repeat + 1, mode=mode, operation=operation,
                                        network=network, storage=storage))
                    save()
                    print('  command: %s\n  concurrent PING: %s' % (network['command'], network['ping']), flush=True)
                    print('  storage mutation / drain / total: %.3f / %.3f / %.3f ms' % tuple(
                        storage[key] / 1e6 for key in ('mutation_ns', 'drain_ns', 'total_ns')), flush=True)
    except (Exception, KeyboardInterrupt) as error:
        metadata['error'] = str(error) or 'Interrupted'
        save()
        print('Benchmark failed: %s; partial results: %s' % (error, result_file), file=sys.stderr)
        return 1
    print('Saved raw samples and configuration: %s' % result_file)
    return 0


if __name__ == '__main__':
    sys.exit(main())
