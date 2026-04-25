# Threads 테스트 케이스 가이드

`threads` 프로젝트를 테스트 기준으로 읽기 위한 문서다.
구현 답은 적지 않고, 각 테스트가 무엇을 검증하는지와 어떤 질문을 던져야 하는지에 집중한다.

기준 파일:

- `pintos/tests/threads/Make.tests`
- `pintos/tests/threads/*.c`
- `pintos/tests/threads/mlfqs/*.c`

## 이 문서를 쓰는 방식

테스트를 볼 때는 아래 순서로 읽는다.

1. 테스트 파일의 맨 위 주석을 읽는다.
2. `msg()` 출력 문장을 읽는다.
3. 어떤 함수가 직접 호출되는지 본다.
4. 어떤 상태 변화가 기대되는지 적는다.
5. 그 다음에만 구현 코드를 본다.

처음부터 `init.c` 전체 흐름을 깊게 읽기보다는, 테스트 하나가 직접 건드리는 함수부터 보는 편이 효율적이다.

예시:

- `alarm-zero` -> `timer_sleep()`
- `priority-preempt` -> `thread_unblock()`, ready list
- `priority-donate-one` -> `lock_acquire()`, `lock_release()`
- `mlfqs-load-1` -> scheduler 갱신 시점, `load_avg`

## 전체 테스트 목록

### Alarm clock

- `alarm-single`
- `alarm-multiple`
- `alarm-simultaneous`
- `alarm-priority`
- `alarm-zero`
- `alarm-negative`

### Priority scheduling / synchronization

- `priority-change`
- `priority-preempt`
- `priority-fifo`
- `priority-sema`
- `priority-condvar`

### Priority donation

- `priority-donate-one`
- `priority-donate-multiple`
- `priority-donate-multiple2`
- `priority-donate-nest`
- `priority-donate-chain`
- `priority-donate-sema`
- `priority-donate-lower`

### Advanced scheduler, MLFQS

- `mlfqs-load-1`
- `mlfqs-load-60`
- `mlfqs-load-avg`
- `mlfqs-recent-1`
- `mlfqs-fair-2`
- `mlfqs-fair-20`
- `mlfqs-nice-2`
- `mlfqs-nice-10`
- `mlfqs-block`

## 카테고리별 읽는 포인트

### Alarm clock

핵심 질문:

- 스레드를 재우는 기준 시각은 무엇인가
- busy waiting 없이 block/unblock으로 처리되는가
- timer tick이 증가할 때 어느 시점에 스레드를 깨우는가
- 같은 tick에 여러 스레드가 깨면 순서가 자연스러운가

테스트별 포인트:

- `alarm-zero`: `timer_sleep(0)`이 즉시 반환되는지 본다.
- `alarm-negative`: 음수 입력이 커널을 깨뜨리지 않는지 본다.
- `alarm-single`: 서로 다른 sleep 시간의 기본 wakeup 순서를 본다.
- `alarm-multiple`: 반복 sleep에서도 순서와 횟수가 안정적인지 본다.
- `alarm-simultaneous`: 같은 tick에 여러 스레드가 깨는 경우를 본다.
- `alarm-priority`: 깨운 뒤 누가 먼저 CPU를 잡는지까지 본다.

### Priority scheduling / synchronization

핵심 질문:

- ready list는 priority를 반영하는가
- 같은 priority끼리는 FIFO를 유지하는가
- 더 높은 priority의 스레드가 ready가 되면 즉시 선점이 일어나는가
- semaphore와 condition variable의 waiter 선택도 priority-aware한가

테스트별 포인트:

- `priority-preempt`: 높은 priority 스레드 등장 시 즉시 양보가 일어나는지 본다.
- `priority-change`: 현재 스레드가 priority를 낮췄을 때 곧바로 선점되는지 본다.
- `priority-fifo`: 같은 priority끼리 실행 순서가 안정적인지 본다.
- `priority-sema`: semaphore waiter 중 최고 priority가 먼저 깨는지 본다.
- `priority-condvar`: condition waiter 중 최고 priority가 먼저 깨는지 본다.

### Priority donation

핵심 질문:

- donation은 언제 시작되고 언제 사라지는가
- base priority와 effective priority를 분리해야 하는가
- 여러 donation이 동시에 들어오면 무엇을 현재 priority로 볼 것인가
- nested donation과 chain donation은 어디까지 전파되어야 하는가

테스트별 포인트:

- `priority-donate-one`: 단일 lock donation의 시작점이다.
- `priority-donate-multiple`: 여러 donation 동시 반영 여부를 본다.
- `priority-donate-multiple2`: lock 해제 순서가 달라도 복구가 맞는지 본다.
- `priority-donate-nest`: nested donation 전파를 본다.
- `priority-donate-chain`: 더 긴 chain donation 전파를 본다.
- `priority-donate-sema`: donation과 다른 동기화 상황이 섞일 때도 흐름이 맞는지 본다.
- `priority-donate-lower`: donation이 살아 있는 동안 base priority 하향이 바로 적용되지 않는지 본다.

### MLFQS

핵심 질문:

- `load_avg`와 `recent_cpu`는 정확히 어느 시점에 갱신되는가
- priority 재계산 주기는 무엇인가
- runnable, blocked, sleeping 상태가 계산에 어떤 영향을 주는가
- timer interrupt에서 과도한 작업을 하면 부작용이 생기지 않는가

테스트별 포인트:

- `mlfqs-load-1`: 작은 부하에서 `load_avg` 변화가 맞는지 본다.
- `mlfqs-load-60`: 큰 부하에서 `load_avg` 추세가 맞는지 본다.
- `mlfqs-load-avg`: 서로 다른 시점에 runnable이 되는 스레드가 섞일 때를 본다.
- `mlfqs-recent-1`: 단일 흐름에서 `recent_cpu` 갱신을 본다.
- `mlfqs-fair-2`, `mlfqs-fair-20`: 같은 nice 값일 때 CPU 분배가 공정한지 본다.
- `mlfqs-nice-2`, `mlfqs-nice-10`: nice 값 차이가 CPU 분배에 반영되는지 본다.
- `mlfqs-block`: blocked 스레드가 계산을 왜곡하지 않는지 본다.

## 테스트를 읽으면서 적어둘 것

각 테스트마다 아래 네 줄을 적어두면 구현 방향이 선명해진다.

1. 직접 호출되는 핵심 함수는 무엇인가
2. 어떤 스레드가 `running`, `ready`, `blocked`로 바뀌는가
3. 어느 시점에 priority 또는 wakeup 판단이 필요한가
4. 이 테스트가 실패하면 가장 먼저 의심할 자료구조는 무엇인가

## 실행 명령

```bash
cd /workspaces/wk09_1/pintos/threads
make
cd build

# 실행 로그 확인
pintos -- -q run alarm-single

# 개별 테스트 pass/fail 확인
make tests/threads/alarm-single.result
cat tests/threads/alarm-single.result

# 전체 확인
make check
```

## 다음 문서

구현 순서와 작업 단위는 아래 문서에서 본다.

- `threads-implementation-roadmap.md`
