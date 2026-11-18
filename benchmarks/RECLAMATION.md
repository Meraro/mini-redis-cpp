# ThreadPool / ValueReclaimer 벤치마크

Python 3 표준 라이브러리와 C++17 컴파일러만 사용합니다. Redis CLI와 추가 패키지는 필요하지 않습니다. 프로젝트 루트에서 실행합니다.

## 시작하기

작게 실행해서 빌드와 측정 흐름을 확인합니다.

```bash
./benchmarks/run_reclamation.sh --keys 4 --members 1000 --repeats 1
```

기본 비교는 다음과 같습니다.

```bash
./benchmarks/run_reclamation.sh
```

별도의 `build/bench/`에 `-O2 -DNDEBUG -pthread`로 서버와 저장소 벤치마크를 빌드합니다. 개발용 `build/kv_server`는 덮어쓰지 않습니다. 이후 Sync/Async × DEL/SET을 각각 3회 실행합니다. 매번 전용 서버를 시작하고 데이터를 준비하며, 추적 로그는 끕니다. 기존 서버를 종료하거나 그 서버의 데이터를 수정하지 않습니다.

기본 데이터는 SortedSet 16개, 각 20,000개 멤버입니다. 생성 과정에서 이름·점수 인덱스가 함께 만들어집니다. 메모리 여유가 적다면 키 수와 멤버 수를 줄이세요. `Ctrl+C`로 중단하면 벤치마크가 시작한 서버를 정리하고 완료된 결과를 보존합니다.

## 선택할 수 있는 조건

```bash
# DEL만, 작업자 2개, 대기 큐 8개, 큰 SortedSet 사용
./benchmarks/run_reclamation.sh --operation del --workers 2 --queue-capacity 8 \
    --keys 32 --members 50000 --repeats 5

# map 백엔드에서 SET 덮어쓰기만 비교
./benchmarks/run_reclamation.sh --backend map --operation set
```

| 옵션 | 기본값 | 의미 |
| --- | --- | --- |
| `--keys` | 16 | 측정 전에 준비할 SortedSet 개수 |
| `--members` | 20000 | SortedSet 하나의 멤버 수 |
| `--repeats` | 3 | 각 조건의 반복 횟수 |
| `--workers` | 1 | Async 작업자 수 |
| `--queue-capacity` | 1024 | 대기 작업 개수 제한; 실행 중인 작업 제외 |
| `--backend` | hash | hash 또는 map |
| `--operation` | both | del, set 또는 both |
| `--output` | build/bench/results | 결과 저장 디렉터리 |

Sync에서는 작업자와 큐 설정을 사용하지 않습니다. Async 큐가 가득 차면 현재 스레드에서 해제합니다. 큐 용량은 메모리 바이트 제한이 아닙니다. 기본 측정에는 제출·대체 처리 횟수 계측이 없으므로, 큐를 작게 설정했다고 대체 처리가 반드시 발생했다고 판단할 수는 없습니다.

## 무엇을 측정하나요?

### 1. 실제 RESP 서버

ZADD를 작은 배치로 보내 데이터를 준비하고 ZCARD로 개수를 검증합니다. 준비 시간과 PING 워밍업은 측정에서 제외합니다. 이후 한 연결은 DEL 또는 SET을 순서대로 보내고, 별도 연결은 PING을 연속해서 보냅니다.

- `command`: 각 DEL/SET 요청부터 응답까지 걸린 시간의 p50/p95/p99/max
- `concurrent PING`: 변경 작업 구간과 겹친 PING의 왕복 지연 분포
- `response_window_ns`: 첫 변경 요청부터 마지막 변경 응답까지의 시간

DEL은 SortedSet 키를 삭제하고, SET은 SortedSet을 작은 문자열로 교체합니다. 응답값도 검증하므로 오류 응답을 성공적인 빠른 처리로 집계하지 않습니다.

이 측정은 클라이언트의 직렬 요청 방식입니다. PING은 응답이 와야 다음 요청을 보내므로 서버가 멈춘 동안의 가상 요청을 추가하지 않습니다. 고정 도착률 부하의 지연 분포나 최대 처리량 측정은 아닙니다. Python 스케줄링, 네트워크 왕복, 클라이언트와 서버의 CPU 경쟁도 포함됩니다. PING 샘플이 없으면 `null`로 표시합니다.

측정 후 전용 서버는 terminate로 종료합니다. 이 경로의 결과는 응답 지연이며, 남은 비동기 작업의 완료나 서버 정상 종료를 보장하는 측정은 아닙니다.

### 2. 저장소 직접 호출

별도 C++ 프로세스에서 같은 크기의 데이터를 준비한 뒤, 네트워크 없이 KeyValueStore를 호출합니다.

- `mutation_ns`: 모든 DEL/SET 호출이 반환할 때까지의 시간
- `drain_ns`: 마지막 호출 반환 후 `waitForReclamation()`이 끝날 때까지의 추가 대기
- `total_ns`: 변경 시작부터 해제 완료까지의 전체 시간

데이터 준비는 시간에서 제외합니다. 해제 작업은 변경 호출 중에도 실행되므로 `drain_ns`만으로 전체 해제 비용을 계산할 수는 없습니다. 실제 서버 측정과는 별도 실행이며 두 시간값을 합산하지 않습니다.

## 결과 읽기

각 실행의 출력과 함께 `build/bench/results/<UTC 시각>/results.json`이 생성됩니다. 설정, 컴파일러, 플랫폼, Git 커밋과 작업 트리 상태, 각 반복의 지연 통계 및 원본 나노초 샘플을 보존합니다. 서버 로그는 같은 디렉터리에 남습니다. 커밋되지 않은 소스의 정확한 내용까지 보관하는 스냅샷은 아닙니다.

우선 다음을 비교하세요.

1. Async에서 명령 응답과 PING의 최대 지연이 줄어드는지
2. 그때 저장소의 전체 완료 시간은 어떻게 달라지는지
3. 작업자 수와 큐 용량을 바꿔도 같은 경향이 반복되는지

기본값의 명령 샘플은 조건당 16개뿐이므로 p99는 사실상 최댓값입니다. PING 샘플 수와 반복별 결과를 함께 보고, 충분한 메모리가 있을 때 키 수와 반복 횟수를 늘리세요. 실행 순서는 반복마다 Sync/Async를 뒤집습니다. 비교 중에는 다른 무거운 작업을 줄이고 동일한 WSL/CPU 환경을 유지하세요. RSS·큐 적체량·대체 처리 횟수는 현재 측정하지 않습니다.

빌드 없이 같은 바이너리로 조건만 바꿀 때는:

```bash
python3 benchmarks/reclamation_bench.py --operation del --workers 2
```
