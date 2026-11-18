# 서버 성능 비교

공식 `redis-benchmark`로 서버 옵션과 부하 조건을 조합하여 처리량과 지연 분포를 비교합니다. Python 3 표준 라이브러리, C++17 컴파일러, `redis-benchmark`가 필요합니다. 현재 환경의 `/usr/bin/redis-benchmark`로 동작을 확인했습니다.

## 실행

```bash
# 작은 실행으로 환경 확인
./benchmarks/run.sh --requests 1000 --keyspace 100 --repeats 1

# 기본 비교: hash/map × sync/async × PING/SET/GET/EXISTS/DEL × 3회
./benchmarks/run.sh
```

`build/bench/kv_server`를 `-O2 -DNDEBUG -pthread`로 빌드합니다. 각 측정마다 전용 서버를 시작하고, 데이터를 준비하고, 응답을 점검한 뒤 공식 도구로 부하를 줍니다. 기존 서버에 접속하거나 그 데이터를 변경하지 않습니다. 전용 서버의 추적 로그는 끕니다. 부하 종료 후 해당 서버만 종료합니다.

데이터 준비와 PING 워밍업은 공식 도구의 측정 시간에서 제외됩니다. 각 조건의 시작 데이터는 동일하며, 반복마다 조건 순서를 뒤집습니다. 빌드 없이 조건을 바꾸려면 `python3 benchmarks/server_bench.py ...`를 사용합니다.

## 옵션 조합

```bash
# 2개 백엔드 × 2개 해제 모드 × 연결 수 × 파이프라인 깊이
./benchmarks/run.sh --backends hash map --reclaim sync async \
    --clients 1 50 --pipelines 1 16 --sizes 64 1024 \
    --commands ping set get exists --requests 100000 --repeats 3

# 비동기 모드의 작업자 수와 큐 용량 비교
./benchmarks/run.sh --reclaim async --workers 1 2 4 \
    --queue-capacities 1 128 1024 --commands set del

# SortedSet 명령 비교
./benchmarks/run.sh --suite sorted-set

# 기본 명령과 SortedSet 명령을 함께 비교
./benchmarks/run.sh --suite basic sorted-set

# 세트에 개별 시나리오 추가
./benchmarks/run.sh --suite basic --commands get-miss ttl

# 수동으로 지정한 명령만 비교
./benchmarks/run.sh --commands get zscore

# 지원하는 시나리오 전체
./benchmarks/run.sh --suite all
```

여러 값을 받는 옵션은 모든 조합을 실행하므로 조건을 한꺼번에 늘리면 실행 수가 빠르게 커집니다. 시작할 때 전체 측정 횟수를 출력합니다. Sync에서는 작업자·큐 설정을 사용하지 않으므로 이 조합을 중복 실행하지 않습니다.

문자열 크기 비교는 준비된 문자열 값에 접근하는 SET·GET·DEL에만 적용합니다. 나머지 명령은 `--sizes`의 첫 번째 크기로 한 번만 실행합니다. 예를 들어 PING이나 SortedSet 명령을 문자열 크기만 바꿔 중복 측정하지 않습니다.

quick 규모의 전체 조합을 직접 지정하려면 다음처럼 실행합니다. 아직 `--profile` 옵션은 없으며, 전체 소요 시간은 조합 수와 데이터 준비 시간에 따라 달라집니다.

```bash
./benchmarks/run.sh --suite all --backends map hash --reclaim sync async \
    --clients 50 --pipelines 1 16 --sizes 64 1024 \
    --keyspace 10000 --requests 10000 --repeats 3
```

`--suite`와 `--commands`를 모두 생략하면 `basic` 세트를 실행합니다. `--commands`만 쓰면 지정한 명령만 실행하고, 두 옵션을 함께 쓰면 세트에 개별 명령을 추가합니다. 여러 세트와 명령 사이에 중복이 있어도 같은 시나리오는 한 번만 포함됩니다. 결과 설정에는 선택한 세트와 확장된 실제 명령 목록을 기록합니다.

| 세트 | 시나리오 |
| --- | --- |
| `basic` | ping, set, get, exists, del |
| `sorted-set` | zadd, zscore, zrank, zrange |
| `all` | 위 두 세트와 get-miss, del-miss, type, ttl |

| 옵션 | 기본값 | 의미 |
| --- | --- | --- |
| `--backends` | hash map | 직접 구현한 HashTable / std::map |
| `--reclaim` | sync async | 동기 / 비동기 값 해제 |
| `--workers` | 1 | 작업자 수 목록, Async에만 적용 |
| `--queue-capacities` | 1024 | 대기 큐 용량 목록, Async에만 적용 |
| `--clients` | 50 | 동시 연결 수 목록 |
| `--pipelines` | 1 | 연결당 파이프라인 깊이 목록 |
| `--sizes` | 64 | 문자열 값 크기 목록, 바이트 단위 |
| `--suite` | 둘 다 생략하면 basic | 벤치마크 세트 목록 |
| `--commands` | 미지정 | 수동 명령 목록; 세트 지정 시 추가 |
| `--requests` | 10000 | 조건별 요청 수 |
| `--keyspace` | 1000 | 미리 준비할 문자열 키 수 / SortedSet 멤버 수 |
| `--repeats` | 3 | 반복 횟수 |
| `--timeout` | 120 | 공식 도구 실행 제한 시간, 초 |
| `--benchmark` | redis-benchmark | 사용할 실행 파일 경로 또는 이름 |
| `--output` | build/bench/server-results | 결과 디렉터리 |

포트는 자동 선택합니다. 주소는 127.0.0.1이고 추적 로그는 비활성화하여 고정합니다. 빌드 최적화 수준도 두 모드에 동일하게 적용합니다.

## 시나리오의 의미

| 이름 | 부하 내용 |
| --- | --- |
| ping | RESP 배열 형태의 PING |
| set | 기존 문자열 키의 값을 같은 크기 문자열로 덮어쓰기 |
| get / get-miss | 존재하는 / 없는 키 조회 |
| exists | 미리 준비한 키의 존재 확인 |
| del | 미리 준비한 키에 무작위 DEL; 반복 키는 삭제 실패로 전환 |
| del-miss | 처음부터 없는 키에 DEL |
| type | 기존 문자열 키의 타입 조회 |
| ttl | 만료 시간을 지정하지 않은 키의 TTL 조회 |
| zadd | 기존 SortedSet 멤버의 점수를 무작위로 갱신; 같은 점수이면 변경 없음 |
| zscore / zrank | 기존 멤버의 점수 / 순위 조회 |
| zrange | 앞쪽 최대 10개 멤버 조회 |

문자열 키는 `bench:000000000000`처럼 공식 도구의 12자리 난수 치환 형식에 맞춰 준비합니다. SortedSet 조회는 별도의 집합을 준비합니다. `--sizes`는 문자열 값 크기이며 SortedSet 멤버 크기를 바꾸는 옵션은 아닙니다. 지원하지 않는 명령이 포함되는 공식 도구의 기본 전체 테스트 대신 사용자 지정 명령을 사용합니다.

DEL은 요청마다 고유한 키를 선택하지 않습니다. `actual_deletions`와 `delete_hit_ratio`를 함께 기록하므로 반드시 확인하세요. 요청 수가 키 수보다 훨씬 많으면 대부분 없는 키를 삭제하는 처리량입니다. 실제 삭제 작업을 많이 포함하려면 `--keyspace`를 충분히 크게 잡되 메모리와 준비 시간을 고려하세요. 정해진 키를 한 번씩 삭제하는 측정은 별도 해제 벤치마크를 사용할 수 있습니다.

이 구성은 각 명령의 단독 부하 비교입니다. 읽기/쓰기 혼합 비율, 고정 도착률 부하, TTL 만료 부하, SET의 신규 삽입 비용, 장시간 큐 적체나 RSS까지 측정하는 종합 부하 생성기는 아닙니다.

## 결과

`build/bench/server-results/<UTC 시각>/`에 다음을 저장합니다.

- `summary.csv`: 조건별 requests/s와 DEL 성공 비율
- `results.json`: 같은 요약과 설정, 플랫폼, 컴파일러, Git 상태, 공식 도구 실행 파일 해시
- `*.benchmark.txt`: 공식 도구가 출력한 전체 지연 분포와 처리량
- `*.server.log`: 전용 서버 로그

설치된 구버전 도구의 지연 통계는 밀리초 단위로 거칠게 표시될 수 있습니다. 지연 정보는 원문으로 보관하며, 제공되지 않은 p99나 소수점 정밀도를 만들어내지 않습니다. 너무 짧은 측정에서 도구가 처리량을 `inf`로 보고하면 JSON에는 `null`과 설명을 기록합니다. 이 경우 `--requests`를 늘리세요. 더 최신 도구를 사용하려면 `--benchmark /path/to/redis-benchmark`로 선택하고 초기 명령 호환성부터 확인하세요. 서버 오류가 검출되면 해당 측정을 중단하고 로그와 완료된 결과를 남깁니다.

requests/s만으로 판단하지 말고 각 반복의 지연 분포와 DEL 성공 비율도 비교하세요. 부하 생성기와 서버가 같은 컴퓨터에서 CPU를 경쟁하며, 짧은 측정이나 작은 데이터는 잡음에 민감합니다. 우선 작은 설정으로 확인하고 요청 수를 늘리세요. 커밋과 작업 트리 상태는 기록하지만 소스 스냅샷까지 저장하지는 않습니다.

## 해제 전용 측정

기존 ThreadPool/ValueReclaimer 측정은 [RECLAMATION.md](RECLAMATION.md)와 `run_reclamation.sh`로 분리했습니다. 큰 값의 해제와 전체 완료 시간을 자세히 볼 때 사용합니다.
