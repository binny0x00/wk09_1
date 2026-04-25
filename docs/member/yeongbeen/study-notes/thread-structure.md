# Thread 중심 구조 정리

현재 단계에서는 Pintos를 thread 중심으로 보는 편이 가장 이해하기 쉽다.

- CPU는 한 번에 하나의 thread만 실행한다.
- 각 thread는 자기 전용 4 KB 페이지 하나를 가진다.
- 그 4 KB 페이지 안에 `struct thread`와 `kernel stack`이 함께 들어 있다.
- 스케줄러는 thread 상태와 ready list를 관리하면서 CPU를 다음 thread로 넘긴다.

## 큰 구조

```mermaid
flowchart TD
    CPU["CPU"] --> REG["Registers<br/>- rip: 현재 실행 위치<br/>- rsp: 현재 커널 스택 위치"]
    REG --> CUR["현재 실행 중인 thread"]
    CUR --> PAGE["해당 thread 전용 4 KB page"]
    PAGE --> TCB["struct thread<br/>- tid<br/>- status<br/>- name<br/>- priority<br/>- elem<br/>- tf<br/>- magic"]
    PAGE --> KSTACK["kernel stack<br/>함수 호출<br/>지역 변수<br/>저장된 문맥"]
    TCB --> QUEUE["ready_list 또는 wait list"]
```

핵심은 CPU의 `rsp`가 현재 실행 중인 thread의 `kernel stack` 안쪽을 가리킨다는 점이다.

## 한 thread의 메모리 배치

```mermaid
flowchart TB
    TOP["높은 주소 (4 KB top)"] --> KS1["kernel stack"]
    KS1 --> KS2["아래 방향으로 성장"]
    KS2 --> RSP["`rsp`는 이 중간 어딘가를 가리킴"]
    RSP --> T["struct thread<br/>페이지 시작 주소에 위치"]
    T --> BOT["낮은 주소 (0 KB base)"]
```

즉 하나의 4 KB 페이지 안에서:

- 맨 아래에는 `struct thread`
- 위쪽에는 `kernel stack`
- `kernel stack`은 위에서 아래로 성장

이 구조 때문에 스택이 너무 커지면 `struct thread`를 침범할 수 있고, 그 결과 `magic` 값이 깨져 `thread_current()` assertion failure가 발생할 수 있다.

## `running_thread()`가 현재 thread를 찾는 방식

```mermaid
flowchart LR
    A["현재 `rsp`<br/>현재 kernel stack 내부 주소"] --> B["`pg_round_down(rsp)`<br/>페이지 시작 주소로 내림"]
    B --> C["`struct thread *`"]
    C --> D["현재 실행 중인 thread"]
```

동작 원리는 다음과 같다.

- `rsp`는 CPU의 스택 포인터 레지스터다.
- 커널이 실행 중일 때 `rsp`는 현재 thread의 `kernel stack` 내부를 가리킨다.
- `rsp`를 페이지 경계로 내리면 그 thread가 가진 4 KB 페이지의 시작 주소가 나온다.
- `struct thread`는 페이지 시작 주소에 있으므로, 이 값이 현재 thread의 주소가 된다.

## Thread 상태 전이

```mermaid
flowchart LR
    RUN["RUNNING"] --> READY["READY"]
    READY --> RUN
    RUN --> BLOCK["BLOCKED"]
    BLOCK --> READY
    RUN --> DYING["DYING"]
```

- `RUNNING`: 현재 CPU에서 실행 중인 상태
- `READY`: 실행 가능하지만 CPU를 기다리는 상태
- `BLOCKED`: 자원이나 이벤트를 기다리며 잠든 상태
- `DYING`: 종료되어 정리될 상태

대표적인 예시는 다음과 같다.

- `thread_yield()`: `RUNNING -> READY`
- `thread_block()`: `RUNNING -> BLOCKED`
- `thread_unblock()`: `BLOCKED -> READY`
- `thread_exit()`: `RUNNING -> DYING`

## 스케줄러 관점

```mermaid
sequenceDiagram
    participant C as Current thread
    participant R as ready_list
    participant S as Scheduler
    participant N as Next thread

    C->>R: yield 시 ready_list에 자신 삽입
    C->>S: do_schedule(THREAD_READY)
    S->>R: 다음 runnable thread 선택
    R-->>S: next thread
    S-->>N: context switch
```

즉 `thread_yield()`는 현재 thread를 잠재우는 것이 아니라:

1. 현재 thread를 다시 `ready_list`에 넣고
2. 상태를 `THREAD_READY`로 바꾸고
3. 스케줄러가 다음 thread를 고르게 만드는 함수다.

따라서 현재 thread는 이후 바로 다시 실행될 수도 있다.

## 한 문장 요약

Pintos의 thread 구조는 "각 thread가 자기 전용 4 KB 페이지 안에 `struct thread`와 `kernel stack`을 함께 가지고, CPU는 현재 `rsp`를 기준으로 그 thread를 찾아 실행한다"라고 정리하면 된다.
