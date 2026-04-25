# Threads 구현 로드맵

`threads`를 완성하기 위한 작업 단위와 진행 순서를 정리한 문서다.
핵심은 처음부터 전체 코드를 다 이해하려 하지 않고, 테스트가 요구하는 기능 단위로 구현 범위를 좁히는 것이다.

구현 답은 적지 않고, 무엇을 먼저 보고 무엇을 나중에 봐야 하는지에 집중한다.

## 기본 원칙

- 구현은 테스트 기반으로 진행한다.
- 전체 흐름은 초반에 얕게 한 번, 기능 묶음을 끝낼 때마다 다시 본다.
- 한 번에 한 문제만 푼다.
- 테스트가 직접 건드리는 함수부터 읽는다.
- `printf`는 짧게 쓰고, `make check` 전에 제거한다.

## 먼저 얕게 볼 파일

처음 30분은 아래 파일만 구조 파악용으로 훑는다.

- `pintos/threads/init.c`
- `pintos/threads/thread.c`
- `pintos/threads/synch.c`
- `pintos/devices/timer.c`
- `pintos/tests/threads/tests.c`

이 단계의 목표는 "무엇이 어디 있는지"만 아는 것이다.
세부 구현을 완전히 이해하려고 오래 머물 필요는 없다.

## 작업 묶음

### 1. Alarm clock

주요 목표:

- busy waiting 제거
- sleeping thread 관리 구조 설계
- timer tick 기준 wakeup 처리

먼저 볼 코드:

- `pintos/tests/threads/alarm-zero.c`
- `pintos/tests/threads/alarm-wait.c`
- `pintos/devices/timer.c`
- 필요 시 `pintos/threads/thread.c`

직접 점검할 함수:

- `timer_sleep()`
- `timer_interrupt()`
- `thread_block()`
- `thread_unblock()`

먼저 확인할 테스트:

- `alarm-zero`
- `alarm-negative`
- `alarm-single`
- `alarm-multiple`
- `alarm-simultaneous`
- `alarm-priority`

완료 기준:

- 0과 음수 sleep 요청이 안전하다.
- 반복 sleep에서도 wakeup 순서가 깨지지 않는다.
- wakeup 뒤 ready queue와 priority 흐름이 맞다.

### 2. Priority scheduling

주요 목표:

- ready list를 priority 기준으로 관리
- 높은 priority 스레드 등장 시 즉시 선점
- 같은 priority에서는 FIFO 유지
- semaphore / condition waiter도 priority 반영

먼저 볼 코드:

- `pintos/tests/threads/priority-preempt.c`
- `pintos/tests/threads/priority-change.c`
- `pintos/tests/threads/priority-fifo.c`
- `pintos/tests/threads/priority-sema.c`
- `pintos/tests/threads/priority-condvar.c`
- `pintos/threads/thread.c`
- `pintos/threads/synch.c`

직접 점검할 함수:

- `thread_unblock()`
- `thread_yield()`
- `thread_set_priority()`
- `sema_down()`
- `sema_up()`
- `cond_wait()`
- `cond_signal()`

완료 기준:

- 더 높은 priority 스레드가 ready가 되면 바로 CPU를 넘긴다.
- 같은 priority끼리는 순서가 불필요하게 흔들리지 않는다.
- 동기화 객체가 최고 priority waiter를 우선 처리한다.

### 3. Priority donation

주요 목표:

- lock holder에게 priority donation 반영
- base priority와 effective priority 분리
- multiple, nested, chain donation 처리
- lock 해제 시 donation 복구

먼저 볼 코드:

- `pintos/tests/threads/priority-donate-one.c`
- `pintos/tests/threads/priority-donate-multiple.c`
- `pintos/tests/threads/priority-donate-lower.c`
- `pintos/tests/threads/priority-donate-nest.c`
- `pintos/tests/threads/priority-donate-chain.c`
- `pintos/threads/synch.c`
- `pintos/threads/thread.c`

직접 점검할 함수:

- `lock_acquire()`
- `lock_release()`
- `thread_set_priority()`
- priority 재계산에 쓰는 보조 함수들

중간에 꼭 정리할 질문:

- 어떤 자료구조로 donation 관계를 보관할 것인가
- wait-on-lock 같은 연결 정보가 필요한가
- 현재 priority를 언제 재계산할 것인가
- donation을 몇 단계까지 전파할 것인가

완료 기준:

- 단일 donation이 된다.
- 여러 donation이 동시에 반영된다.
- nested, chain donation이 전파된다.
- lock release 뒤 priority가 올바르게 복구된다.

### 4. MLFQS

주요 목표:

- donation 경로와 MLFQS 경로를 분리
- `load_avg`, `recent_cpu`, priority 갱신 시점 구현
- nice 값 반영
- blocked / ready / running 상태가 계산에 미치는 영향 점검

먼저 볼 코드:

- `pintos/tests/threads/mlfqs-load-1.c`
- `pintos/tests/threads/mlfqs-recent-1.c`
- `pintos/tests/threads/mlfqs-load-60.c`
- `pintos/tests/threads/mlfqs-load-avg.c`
- `pintos/tests/threads/mlfqs-fair.c`
- `pintos/threads/thread.c`
- `pintos/devices/timer.c`

직접 점검할 함수:

- timer tick 처리 경로
- priority 재계산 함수
- `thread_set_nice()`
- `thread_get_recent_cpu()`
- `thread_get_load_avg()`

중간에 꼭 정리할 질문:

- 매 tick마다 해야 하는 일과 매 초마다 해야 하는 일을 구분했는가
- fixed-point 계산이 필요한 값은 무엇인가
- idle thread를 계산에서 제외해야 하는 지점은 어디인가
- timer interrupt에서 너무 많은 일을 하면 어떤 테스트가 깨질까

완료 기준:

- 작은 부하와 큰 부하에서 `load_avg` 추세가 맞다.
- `recent_cpu`가 tick 경계에 맞게 갱신된다.
- 같은 nice끼리는 공정하고, 다른 nice끼리는 차등 분배가 된다.
- blocked 상태가 계산을 왜곡하지 않는다.

## 전체 흐름은 언제 볼까

### 시작 직후

한 번만 가볍게 본다.

목표:

- 부팅 흐름
- 테스트 실행 경로
- scheduler 관련 파일 위치 파악

여기서 깊게 파고들지 않는다.

### Alarm 기본 테스트 통과 후

이 시점에 전체 흐름을 다시 보면 `block`, `unblock`, `tick`, `ready list`가 연결된다.

다시 볼 대상:

- `init.c`
- `timer.c`
- `thread.c`

### Priority scheduling 통과 후

이 시점에 ready queue와 synch primitive가 어떻게 엮이는지 다시 본다.

다시 볼 대상:

- `thread.c`
- `synch.c`

### Donation 들어가기 직전

이때는 thread 구조체와 lock 구조체가 어떤 관계를 가져야 할지 다시 정리한다.

### MLFQS 시작 직전

priority donation 구현과 advanced scheduler 구현이 섞이지 않도록 분리 기준을 잡는다.

## 5일 계획

### Day 1

- 얕은 전체 구조 파악
- `alarm-zero`, `alarm-negative`
- `alarm-single`, `alarm-multiple`

### Day 2

- `alarm-simultaneous`, `alarm-priority`
- `priority-preempt`, `priority-change`

### Day 3

- `priority-fifo`, `priority-sema`, `priority-condvar`
- `priority-donate-one`, `priority-donate-multiple`, `priority-donate-lower`

### Day 4

- `priority-donate-nest`, `priority-donate-chain`, `priority-donate-multiple2`, `priority-donate-sema`
- `mlfqs-load-1`, `mlfqs-recent-1`

### Day 5

- `mlfqs-load-60`, `mlfqs-load-avg`
- `mlfqs-fair-2`, `mlfqs-fair-20`
- `mlfqs-nice-2`, `mlfqs-nice-10`, `mlfqs-block`
- `make check`

## 막힐 때의 확인 순서

1. 테스트 주석을 다시 읽는다.
2. `msg()` 출력 순서를 읽는다.
3. 실패한 테스트가 직접 호출하는 함수부터 본다.
4. 그 함수가 바꾸는 상태를 적는다.
5. 필요할 때만 상위 호출 흐름으로 올라간다.

## 추천 실행 명령

```bash
cd /workspaces/wk09_1/pintos/threads
make
cd build

# 단일 실행 로그 확인
pintos -- -q run alarm-single

# 개별 테스트 확인
make tests/threads/alarm-single.result
cat tests/threads/alarm-single.result

# 전체 확인
make check
```

## 연결 문서

테스트를 어떻게 읽을지는 아래 문서를 본다.

- `threads-test-cases.md`
