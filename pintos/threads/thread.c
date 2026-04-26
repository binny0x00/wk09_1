/* ============================================================
 * thread.c -- 스레드 생성, 스케줄링, 상태 전이
 *
 * Pintos의 스레드 관리 핵심 파일.
 * Project 1에서 가장 많이 수정하는 파일이다.
 *
 * 주요 함수:
 *   thread_init()     - 스레드 시스템 초기화 (main 스레드 등록)
 *   thread_start()    - idle 스레드 생성 + 인터럽트 ON
 *   thread_create()   - 새 커널 스레드 생성
 *   thread_block()    - 현재 스레드를 BLOCKED 상태로 전환
 *   thread_unblock()  - BLOCKED 스레드를 READY로 전환
 *   thread_yield()    - CPU 양보 (READY로 돌아감)
 *   schedule()        - 다음 스레드를 골라 컨텍스트 스위칭
 *
 * Project 1 수정 대상:
 *   Phase 1: init_thread()에 wake_tick 초기화 추가
 *   Phase 2: thread_create(), thread_unblock(), thread_yield()에
 *            우선순위 정렬 + 선점 체크 추가
 *   Phase 3: init_thread()에 donation 필드 초기화,
 *            thread_set_priority()에 donation 고려 로직 추가
 *   Phase 4: MLFQS 계산 함수 추가 (mlfqs_recalc_priority 등)
 * ============================================================ */
#include "threads/thread.h"
#include <debug.h>
#include <stddef.h>
#include <random.h>
#include <stdio.h>
#include <string.h>
#include "threads/flags.h"
#include "threads/interrupt.h"
#include "threads/intr-stubs.h"
#include "threads/palloc.h"
#include "threads/synch.h"
#include "threads/vaddr.h"
#include "intrinsic.h"
#ifdef USERPROG
#include "userprog/process.h"
#include <time.h>
#endif

/* Random value for struct thread's `magic' member.
   Used to detect stack overflow.  See the big comment at the top
   of thread.h for details. */
#define THREAD_MAGIC 0xcd6abf4b

/* Random value for basic thread
   Do not modify this value. */
#define THREAD_BASIC 0xd42df210

/* List of processes in THREAD_READY state, that is, processes
   that are ready to run but not actually running. */
static struct list ready_list;

/* 잠재울 스레드 목록 */
static struct list sleep_list;

/* Idle thread. */
static struct thread *idle_thread;

/* Initial thread, the thread running init.c:main(). */
static struct thread *initial_thread;

/* Lock used by allocate_tid(). */
static struct lock tid_lock;

/* Thread destruction requests */
static struct list destruction_req;

/* Statistics. */
static long long idle_ticks;    /* # of timer ticks spent idle. */
static long long kernel_ticks;  /* # of timer ticks in kernel threads. */
static long long user_ticks;    /* # of timer ticks in user programs. */

/* Scheduling. */
#define TIME_SLICE 4            /* # of timer ticks to give each thread. */
static unsigned thread_ticks;   /* # of timer ticks since last yield. */

/* If false (default), use round-robin scheduler.
   If true, use multi-level feedback queue scheduler.
   Controlled by kernel command-line option "-o mlfqs". */
bool thread_mlfqs;

static void kernel_thread (thread_func *, void *aux);

static void idle (void *aux UNUSED);
static struct thread *next_thread_to_run (void);
static void init_thread (struct thread *, const char *name, int priority);
static void do_schedule(int status);
static void schedule (void);
static tid_t allocate_tid (void);

static bool wake_tick_less(const struct list_elem *a_, const struct list_elem *b_, void *aux);
static bool push_tick_high(const struct list_elem *a_, const struct list_elem *b_, void *aux);
/* Returns true if T appears to point to a valid thread. */
#define is_thread(t) ((t) != NULL && (t)->magic == THREAD_MAGIC)

/* Returns the running thread.
 * Read the CPU's stack pointer `rsp', and then round that
 * down to the start of a page.  Since `struct thread' is
 * always at the beginning of a page and the stack pointer is
 * somewhere in the middle, this locates the curent thread. */
#define running_thread() ((struct thread *) (pg_round_down (rrsp ())))


// Global descriptor table for the thread_start.
// Because the gdt will be setup after the thread_init, we should
// setup temporal gdt first.
static uint64_t gdt[3] = { 0, 0x00af9a000000ffff, 0x00cf92000000ffff };

/* Initializes the threading system by transforming the code
   that's currently running into a thread.  This can't work in
   general and it is possible in this case only because loader.S
   was careful to put the bottom of the stack at a page boundary.

   Also initializes the run queue and the tid lock.

   After calling this function, be sure to initialize the page
   allocator before trying to create any threads with
   thread_create().

   It is not safe to call thread_current() until this function
   finishes. */
void
thread_init (void) {
	ASSERT (intr_get_level () == INTR_OFF);

	/* 임시 GDT를 CPU에 로드한다.
	 * 이 GDT에는 유저 컨텍스트가 없다.
	 * 나중에 gdt_init()에서 유저 세그먼트를 포함한 GDT로 교체한다. */
	struct desc_ptr gdt_ds = {
		.size = sizeof (gdt) - 1,
		.address = (uint64_t) gdt
	};
	lgdt (&gdt_ds);

	/* 전역 자료구조 초기화 */
	lock_init (&tid_lock);       /* tid 할당용 락 */
	list_init (&ready_list);     /* 실행 대기 큐 */
	list_init (&sleep_list);     /* sleep 중인 스레드 큐 */
	list_init (&destruction_req); /* 종료 스레드 해제 대기열 */

	/* 현재 실행 흐름을 "main" 스레드로 등록한다.
	 * running_thread() 매크로로 현재 스택 포인터에서 thread 구조체를 찾고,
	 * init_thread()로 이름, 우선순위, magic 등을 설정한다. */

	initial_thread = running_thread ();
	init_thread (initial_thread, "main", PRI_DEFAULT);
	initial_thread->status = THREAD_RUNNING;
	initial_thread->tid = allocate_tid ();
}

/* ============================================================
 * thread_start -- 스케줄러 시작
 *
 * 1. idle 스레드를 생성한다.
 * 2. 인터럽트를 ON으로 바꾼다.
 *    -> 이 시점부터 timer_interrupt()가 매 틱마다 호출된다.
 *    -> 선점형 스케줄링이 시작된다.
 * 3. idle 스레드가 초기화를 마칠 때까지 세마포어로 대기한다.
 *
 * idle 스레드가 필요한 이유:
 *   ready_list가 비었을 때 schedule()이 선택할 스레드가 없으면
 *   커널이 멈춘다. idle 스레드가 이때 CPU를 잡아서
 *   hlt 명령으로 저전력 대기 상태를 유지한다.
 * ============================================================ */
void
thread_start (void) {
	/* idle 스레드를 최소 우선순위(PRI_MIN = 0)로 생성한다.
	 * 세마포어를 넘겨서, idle 스레드가 초기화를 완료하면
	 * sema_up()으로 알려주도록 한다. */
	struct semaphore idle_started;
	sema_init (&idle_started, 0);
	thread_create ("idle", PRI_MIN, idle, &idle_started);

	/* 인터럽트를 켠다.
	 * 이 순간부터 timer_interrupt()가 주기적으로 호출된다. */
	intr_enable ();

	/* idle 스레드가 idle_thread 전역변수를 설정하고
	 * sema_up()을 호출할 때까지 여기서 대기한다. */
	sema_down (&idle_started);
}

/* ============================================================
 * thread_tick -- 타이머 틱마다 호출되는 통계 + 선점 함수
 *
 * timer_interrupt() -> thread_tick() 순서로 매 틱(10ms)마다 호출된다.
 * 외부 인터럽트 컨텍스트에서 실행되므로 잠들거나 락을 잡으면 안 된다.
 *
 * 하는 일:
 *   1. 현재 스레드 종류에 따라 idle/kernel/user ticks를 증가시킨다.
 *   2. thread_ticks가 TIME_SLICE(4) 이상이면 선점을 요청한다.
 *      -> intr_yield_on_return()은 인터럽트 핸들러가 끝난 뒤
 *         thread_yield()를 호출하도록 예약하는 함수다.
 *
 * [Phase 4] MLFQS에서는 여기에 recent_cpu 증가,
 *           우선순위 재계산 로직을 추가한다.
 * ============================================================ */
void
thread_tick (void) {
	struct thread *t = thread_current ();

	/* 통계 업데이트: 어떤 종류의 스레드가 CPU를 사용했는지 기록 */
	if (t == idle_thread)
		idle_ticks++;              /* idle 스레드가 돌았다 = CPU가 놀고 있었다 */
#ifdef USERPROG
	else if (t->pml4 != NULL)
		user_ticks++;              /* 유저 프로세스가 돌았다 */
#endif
	else
		kernel_ticks++;            /* 커널 스레드가 돌았다 */

	/* 타임 슬라이스 만료 체크.
	 * thread_ticks를 1 증가시키고, TIME_SLICE(4틱 = 40ms) 이상이면
	 * 이 인터럽트가 끝난 뒤 thread_yield()를 호출하도록 요청한다.
	 * -> 현재 스레드가 ready_list 뒤로 가고, 다른 스레드가 실행된다. */
	if (++thread_ticks >= TIME_SLICE)
		intr_yield_on_return ();
}

/* ============================================================
 * thread_print_stats -- 스레드 실행 통계 출력
 *
 * power_off() -> print_stats()에서 호출된다.
 * "Thread: 0 idle ticks, 581 kernel ticks, 0 user ticks" 형태로 출력.
 *
 * idle_ticks가 0이면 CPU가 한 번도 쉬지 못했다는 뜻이다.
 * Phase 1(Alarm Clock) 구현 전에는 busy-wait 때문에 항상 0이다.
 * ============================================================ */
void
thread_print_stats (void) {
	printf ("Thread: %lld idle ticks, %lld kernel ticks, %lld user ticks\n",
			idle_ticks, kernel_ticks, user_ticks);
}

/* Creates a new kernel thread named NAME with the given initial
   PRIORITY, which executes FUNCTION passing AUX as the argument,
   and adds it to the ready queue.  Returns the thread identifier
   for the new thread, or TID_ERROR if creation fails.

   지정된 초기 우선순위(PRIORITY)를 가진 NAME이라는 이름의 새 커널 스레드를 생성하며,
   이 스레드는 AUX를 인수로 전달받아 FUNCTION을 실행하고, 이를 ready list에 추가합니다.
   새 스레드의 스레드 식별자를 반환하며, 생성 실패 시 TID_ERROR를 반환합니다.

   If thread_start() has been called, then the new thread may be
   scheduled before thread_create() returns.  It could even exit
   before thread_create() returns.  Contrariwise, the original
   thread may run for any amount of time before the new thread is
   scheduled.  Use a semaphore or some other form of
   synchronization if you need to ensure ordering.

   thread_start()가 호출된 경우, thread_create()가 반환되기 전에 새 스레드가 스케줄링될 수 있습니다.
   심지어 thread_create()가 반환되기 전에 종료될 수도 있습니다.
   반대로, 새 스레드가 스케줄링되기 전까지 기존 스레드가 얼마든지 실행될 수 있습니다.
   순서를 보장해야 하는 경우 세마포어(semaphore)나 다른 형태의 동기화 기법을 사용하십시오.

   The code provided sets the new thread's `priority' member to
   PRIORITY, but no actual priority scheduling is implemented.
   Priority scheduling is the goal of Problem 1-3.

   제공된 코드는 새 스레드의 `priority' 멤버를 PRIORITY로 설정하지만,
   실제 우선순위 스케줄링은 구현되어 있지 않습니다.
   우선순위 스케줄링은 문제 1-3의 목표입니다.
   */
/* ============================================================
 * thread_create -- 새 커널 스레드를 생성하고 ready_list에 넣는다
 *
 * 인자:
 *   name     - 스레드 이름 (디버깅용, 최대 15자)
 *   priority - 초기 우선순위 (PRI_MIN=0 ~ PRI_MAX=63)
 *   function - 스레드가 실행할 함수 포인터
 *   aux      - function에 전달할 인자
 *
 * 반환값:
 *   성공 시 새 스레드의 tid, 실패 시 TID_ERROR
 *
 * 동작 순서:
 *   1. 페이지(4KB) 하나를 할당받아 스레드 구조체 + 스택으로 사용
 *   2. init_thread()로 구조체를 초기화
 *   3. 인터럽트 프레임(tf)에 kernel_thread 함수 주소와 인자를 설정
 *      -> 이 스레드가 처음 스케줄되면 kernel_thread(function, aux) 실행
 *   4. thread_unblock()으로 ready_list에 넣는다
 *
 * [Phase 2] thread_unblock() 이후, 새 스레드의 우선순위가
 *           현재 스레드보다 높으면 즉시 thread_yield()로 선점해야 한다.
 *
 * 메모리 구조:
 *   +-----------+ <-- palloc_get_page()가 반환한 주소
 *   | struct    |
 *   | thread    |     <- 페이지 시작 부분
 *   +-----------+
 *   |           |
 *   |  커널     |
 *   |  스택     |     <- 위에서 아래로 성장
 *   |     |     |
 *   |     v     |
 *   +-----------+ <-- 페이지 끝 (tf.rsp 초기값)
 * ============================================================ */
tid_t
thread_create (const char *name, int priority,
		thread_func *function, void *aux) {
	struct thread *t;
	tid_t tid;

	ASSERT (function != NULL);

	/* 1. 페이지 할당 (4KB, 0으로 초기화) */
	t = palloc_get_page (PAL_ZERO);
	if (t == NULL)
		return TID_ERROR;

	/* Initialize thread. */
	init_thread (t, name, priority);
	tid = t->tid = allocate_tid ();

	/* Call the kernel_thread if it scheduled.
	 * Note) rdi is 1st argument, and rsi is 2nd argument.
	 *
	 * kernel_thread(function, aux)
	 */
	t->tf.rip = (uintptr_t) kernel_thread;
	t->tf.R.rdi = (uint64_t) function;
	t->tf.R.rsi = (uint64_t) aux;
	t->tf.ds = SEL_KDSEG;	// data segment
	t->tf.es = SEL_KDSEG;	// extra segment
	t->tf.ss = SEL_KDSEG;	// stack segment
	t->tf.cs = SEL_KCSEG;	// code segment
	t->tf.eflags = FLAG_IF;

	/* Add to run queue. */
	thread_unblock (t);

	return tid;
}

/* Puts the current thread to sleep.  It will not be scheduled
   again until awoken by thread_unblock().

   This function must be called with interrupts turned off.  It
   is usually a better idea to use one of the synchronization
   primitives in synch.h. */
void
thread_block (void) {
	ASSERT (!intr_context ());
	ASSERT (intr_get_level () == INTR_OFF);
	thread_current ()->status = THREAD_BLOCKED;
	schedule ();
}

/* Transitions a blocked thread T to the ready-to-run state.
   This is an error if T is not blocked.  (Use thread_yield() to
   make the running thread ready.)

   This function does not preempt the running thread.  This can
   be important: if the caller had disabled interrupts itself,
   it may expect that it can atomically unblock a thread and
   update other data. */
void
thread_unblock (struct thread *t) {
	enum intr_level old_level;

	ASSERT (is_thread (t));

	old_level = intr_disable ();
	ASSERT (t->status == THREAD_BLOCKED);

	// ready_list에 우선순위 기준으로 정렬해서 넣기
	list_insert_ordered(&ready_list, &(t->elem), push_tick_high, &(t->priority));
	
	t->status = THREAD_READY;
	intr_set_level (old_level);
}

bool
push_tick_high(const struct list_elem *a_, const struct list_elem *b_, void *aux)
{
	const struct thread *a = list_entry(a_, struct thread, elem);
	const struct thread *b = list_entry(b_, struct thread, elem);

	return a->priority > b->priority;
}

/* Returns the name of the running thread. */
const char *
thread_name (void) {
	return thread_current ()->name;
}

/* ============================================================
 * thread_current -- 현재 실행 중인 스레드의 포인터를 반환
 *
 * running_thread() 매크로를 호출한 뒤 건전성 검사를 추가한 버전.
 *
 * ASSERT 실패 원인:
 *   1. magic이 THREAD_MAGIC이 아니다 -> 스택 오버플로우
 *      (struct thread는 4KB 페이지의 시작, 스택은 끝에서 자라므로
 *       큰 지역변수나 깊은 재귀로 스택이 넘치면 magic을 덮어쓴다)
 *   2. status가 THREAD_RUNNING이 아니다 -> 내부 로직 버그
 * ============================================================ */
struct thread *
thread_current (void) {
	struct thread *t = running_thread ();

	/* Make sure T is really a thread.
	   If either of these assertions fire, then your thread may
	   have overflowed its stack.  Each thread has less than 4 kB
	   of stack, so a few big automatic arrays or moderate
	   recursion can cause stack overflow. */
	ASSERT (is_thread (t));
	ASSERT (t->status == THREAD_RUNNING);

	return t;
}

/* 현재 실행 중인 스레드의 tid를 반환한다. */
tid_t
thread_tid (void) {
	return thread_current ()->tid;
}

/* ============================================================
 * thread_exit -- 현재 스레드를 종료
 *
 * 현재 스레드의 상태를 THREAD_DYING으로 바꾸고
 * schedule()로 다른 스레드를 실행시킨다.
 * 이 함수는 절대 리턴하지 않는다(NOT_REACHED).
 *
 * DYING 상태인 스레드의 메모리는 다음 schedule() 호출 시
 * destruction_req에서 꺼내져서 해제된다.
 * ============================================================ */
void
thread_exit (void) {
	ASSERT (!intr_context ());  /* 인터럽트 핸들러에서 호출 금지 */

#ifdef USERPROG
	process_exit ();
#endif

	/* 인터럽트를 끄고 DYING 상태로 전환한 뒤 스케줄한다.
	 * 이 스레드의 메모리는 다음 스케줄 때 해제된다. */
	intr_disable ();
	do_schedule (THREAD_DYING);
	NOT_REACHED ();
}

/* ============================================================
 * thread_yield -- CPU를 양보
 *
 * 현재 스레드를 ready_list에 넣고 다른 스레드를 실행시킨다.
 * BLOCKED가 아니라 READY 상태로 가므로, 곧바로 다시 스케줄될 수 있다.
 *
 * 사용 시점:
 *   - thread_tick()에서 타임 슬라이스 만료 시 (선점)
 *   - timer_sleep()에서 busy-wait 루프 (Phase 1 이전)
 *   - [Phase 2] 우선순위가 더 높은 스레드가 생겼을 때 자발적 양보
 *
 * [Phase 2] list_push_back 대신 우선순위 순으로 삽입해야 한다.
 * ============================================================ */
void
thread_yield (void) {
	struct thread *curr = thread_current ();
	enum intr_level old_level;

	ASSERT (!intr_context ());  /* 인터럽트 핸들러에서 호출 금지 */

	old_level = intr_disable ();

	/* idle 스레드는 ready_list에 넣지 않는다.
	 * idle은 ready_list가 빌 때만 next_thread_to_run()에서 직접 반환된다. */
	if (curr != idle_thread)
		list_push_back (&ready_list, &curr->elem);

	/* 현재 스레드를 READY로 바꾸고 다른 스레드로 전환한다. */
	do_schedule (THREAD_READY);

	intr_set_level (old_level);
}

/* ============================================================
 * thread_set_priority -- 현재 스레드의 우선순위를 변경
 *
 * [Phase 2] 우선순위 변경 후, ready_list에 자신보다 높은
 *           우선순위 스레드가 있으면 thread_yield()로 양보해야 한다.
 *
 * [Phase 3] priority donation이 있을 때:
 *           new_priority를 original_priority에 저장하고,
 *           기부받은 우선순위와 비교하여 더 높은 값을 사용해야 한다.
 *
 * [Phase 4] MLFQS 모드(thread_mlfqs == true)에서는
 *           이 함수가 아무 일도 하지 않아야 한다.
 *           스케줄러가 우선순위를 자동 계산하기 때문이다.
 * ============================================================ */
void
thread_set_priority (int new_priority) {
	thread_current ()->priority = new_priority;
}

/* 현재 스레드의 우선순위를 반환한다. */
int
thread_get_priority (void) {
	return thread_current ()->priority;
}

/* ============================================================
 * MLFQS 관련 함수 (Phase 4에서 구현)
 *
 * 아래 4개 함수는 MLFQS 스케줄러에서 사용하는 값을 설정/반환한다.
 * Phase 4 구현 전까지는 빈 껍데기 상태다.
 * ============================================================ */

/* 현재 스레드의 nice 값을 설정한다.
 * nice: -20(공격적) ~ 20(양보적).
 * nice가 높을수록 priority가 낮아져서 CPU를 덜 받는다.
 *
 * [Phase 4] nice 변경 후 우선순위를 재계산하고,
 *           필요하면 thread_yield()로 양보해야 한다. */
void
thread_set_nice (int nice UNUSED) {
	/* TODO: Phase 4에서 구현 */
}

/* 현재 스레드의 nice 값을 반환한다. */
int
thread_get_nice (void) {
	/* TODO: Phase 4에서 구현 */
	return 0;
}

/* 시스템 load_avg의 100배를 정수로 반환한다.
 * load_avg: 최근 1분간 ready_list의 평균 스레드 수.
 * 실제 값은 fixed-point(17.14 형식)이므로
 * 100을 곱하고 정수로 변환하여 반환한다. */
int
thread_get_load_avg (void) {
	/* TODO: Phase 4에서 구현 */
	return 0;
}

/* 현재 스레드의 recent_cpu 값의 100배를 정수로 반환한다.
 * recent_cpu: 이 스레드가 최근에 사용한 CPU 시간의 추정치.
 * 값이 클수록 priority가 낮아진다. */
int
thread_get_recent_cpu (void) {
	/* TODO: Phase 4에서 구현 */
	return 0;
}

/* ============================================================
 * idle -- idle 스레드의 본체
 *
 * ready_list가 비었을 때 CPU를 차지하는 특수 스레드.
 *
 * 동작:
 *   1. idle_thread 전역변수에 자기 자신을 등록한다.
 *   2. sema_up()으로 thread_start()에게 초기화 완료를 알린다.
 *   3. 무한 루프: thread_block()으로 자신을 BLOCKED로 만든 뒤,
 *      sti; hlt 명령어로 인터럽트를 켜고 CPU를 멈춘다.
 *
 * sti와 hlt가 원자적으로 실행되는 이유:
 *   x86의 sti 명령어는 "다음 명령어가 끝날 때까지" 인터럽트를
 *   비활성화 상태로 유지한다. 따라서 sti 직후의 hlt가 실행되기 전에
 *   인터럽트가 끼어들 수 없다.
 *   만약 sti와 hlt 사이에 인터럽트가 끼어들면,
 *   인터럽트 처리 후 hlt가 실행되어 다음 인터럽트까지
 *   최대 1틱(10ms)을 낭비할 수 있다.
 *
 * idle 스레드는 ready_list에 들어가지 않는다.
 * next_thread_to_run()에서 ready_list가 비면 직접 idle_thread를 반환한다.
 * ============================================================ */
static void
idle (void *idle_started_ UNUSED) {
	struct semaphore *idle_started = idle_started_;

	idle_thread = thread_current ();
	sema_up (idle_started);

	for (;;) {
		/* BLOCKED로 전환 -> schedule()이 다른 스레드를 실행한다.
		 * 다른 스레드가 없으면 여기로 돌아와서 아래 hlt를 실행한다. */
		intr_disable ();
		thread_block ();

		/* 인터럽트를 켜고(sti) CPU를 멈춘다(hlt).
		 * 다음 인터럽트(주로 timer_interrupt)가 오면 깨어난다. */
		asm volatile ("sti; hlt" : : : "memory");
	}
}

/* ============================================================
 * kernel_thread -- 커널 스레드의 진입점
 *
 * thread_create()에서 tf.rip에 이 함수 주소를 넣어둔다.
 * 스레드가 처음 스케줄되면 do_iret()이 인터럽트 프레임을 복원하여
 * 이 함수를 호출한다.
 *
 * 동작:
 *   1. 인터럽트를 켠다 (schedule()은 인터럽트 OFF 상태로 전환하므로)
 *   2. function(aux)를 실행한다 (스레드의 실제 작업)
 *   3. function()이 리턴하면 thread_exit()로 스레드를 종료한다
 * ============================================================ */
static void
kernel_thread (thread_func *function, void *aux) {
	ASSERT (function != NULL);

	intr_enable ();       /* 스케줄러가 인터럽트를 끄고 오므로 다시 켠다 */
	function (aux);       /* 스레드의 실제 작업 실행 */
	thread_exit ();       /* function()이 리턴하면 스레드 종료 */
}


/* ============================================================
 * init_thread -- 스레드 구조체의 기본 초기화
 *
 * palloc_get_page()로 할당받은 페이지를 스레드로 세팅한다.
 * 상태는 THREAD_BLOCKED으로 시작한다 (thread_unblock()으로 READY 전환).
 *
 * 초기화 항목:
 *   - 구조체 전체를 0으로 밀기 (memset)
 *   - status = BLOCKED
 *   - name = 스레드 이름 (최대 15자 + NULL)
 *   - tf.rsp = 페이지 끝 (스택 바닥)
 *   - priority = 전달받은 우선순위
 *   - magic = THREAD_MAGIC (스택 오버플로우 감지용)
 *
 * [Phase 1] 여기에 wake_tick = 0 초기화 추가
 * [Phase 3] 여기에 original_priority, wait_on_lock,
 *           donations 리스트 초기화 추가
 * [Phase 4] 여기에 nice = 0, recent_cpu = 0 초기화 추가
 * ============================================================ */
static void
init_thread (struct thread *t, const char *name, int priority) {
	ASSERT (t != NULL);
	ASSERT (PRI_MIN <= priority && priority <= PRI_MAX);
	ASSERT (name != NULL);

	memset (t, 0, sizeof *t);         /* 구조체 전체를 0으로 초기화 */
	t->status = THREAD_BLOCKED;       /* 초기 상태는 BLOCKED */
	strlcpy (t->name, name, sizeof t->name);  /* 이름 복사 (최대 15자) */

	/* 스택 포인터를 페이지 끝으로 설정한다.
	 * void* 하나만큼 빼는 이유: x86-64 호출 규약에서
	 * 함수 진입 시 rsp가 16바이트 정렬에서 8바이트 어긋나야 하기 때문이다.
	 * (CALL 명령이 리턴 주소 8바이트를 push하므로) */
	t->tf.rsp = (uint64_t) t + PGSIZE - sizeof (void *);

	t->priority = priority;           /* 우선순위 설정 */
	t->magic = THREAD_MAGIC;          /* 스택 오버플로우 감지용 매직 넘버 */
}

/* ============================================================
 * next_thread_to_run -- ready_list에서 다음 실행할 스레드를 꺼낸다
 *
 * ready_list가 비어있으면 idle_thread를 반환한다.
 * 비어있지 않으면 맨 앞 원소를 pop하여 반환한다.
 *
 * [Phase 2] ready_list가 우선순위 내림차순으로 정렬되어 있으면
 *           list_pop_front()만으로 최고 우선순위 스레드를 꺼낼 수 있다.
 *           정렬하지 않았다면 여기서 list_max()로 찾아야 한다.
 * ============================================================ */
static struct thread *
next_thread_to_run (void) {
	if (list_empty (&ready_list))
		return idle_thread;
	else
		return list_entry (list_pop_front (&ready_list), struct thread, elem);
}

/* ============================================================
 * do_iret -- 인터럽트 프레임을 복원하여 스레드를 실행
 *
 * 인터럽트 리턴(iretq) 명령어를 사용하여 tf에 저장된
 * 레지스터 값들을 CPU에 복원한다.
 *
 * 복원 순서:
 *   1. rsp를 tf의 시작 주소로 설정
 *   2. r15~rax를 순서대로 복원
 *   3. ds, es 세그먼트 레지스터 복원
 *   4. iretq 실행: rip, cs, eflags, rsp, ss를 한번에 복원
 *      -> 이 시점에서 새 스레드의 코드가 실행되기 시작한다
 * ============================================================ */
void
do_iret (struct intr_frame *tf) {
	__asm __volatile(
			"movq %0, %%rsp\n"          /* rsp = tf 시작 주소 */
			"movq 0(%%rsp),%%r15\n"     /* 범용 레지스터 복원 */
			"movq 8(%%rsp),%%r14\n"
			"movq 16(%%rsp),%%r13\n"
			"movq 24(%%rsp),%%r12\n"
			"movq 32(%%rsp),%%r11\n"
			"movq 40(%%rsp),%%r10\n"
			"movq 48(%%rsp),%%r9\n"
			"movq 56(%%rsp),%%r8\n"
			"movq 64(%%rsp),%%rsi\n"
			"movq 72(%%rsp),%%rdi\n"
			"movq 80(%%rsp),%%rbp\n"
			"movq 88(%%rsp),%%rdx\n"
			"movq 96(%%rsp),%%rcx\n"
			"movq 104(%%rsp),%%rbx\n"
			"movq 112(%%rsp),%%rax\n"
			"addq $120,%%rsp\n"         /* 범용 레지스터 영역 건너뛰기 */
			"movw 8(%%rsp),%%ds\n"      /* 세그먼트 레지스터 복원 */
			"movw (%%rsp),%%es\n"
			"addq $32, %%rsp\n"         /* 세그먼트 영역 건너뛰기 */
			"iretq"                     /* rip, cs, eflags, rsp, ss 복원 */
			: : "g" ((uint64_t) tf) : "memory");
}

/* ============================================================
 * thread_launch -- 컨텍스트 스위칭 실행
 *
 * 현재 스레드의 레지스터를 인터럽트 프레임(tf)에 저장하고,
 * 새 스레드 th의 인터럽트 프레임을 do_iret()으로 복원한다.
 *
 * 이 함수가 호출되는 시점:
 *   - schedule()에서 curr != next일 때
 *   - 인터럽트는 반드시 OFF 상태여야 한다
 *
 * 핵심 원리:
 *   현재 레지스터 상태를 tf_cur에 저장해두면,
 *   나중에 이 스레드가 다시 스케줄될 때 do_iret()이
 *   tf_cur를 복원하여 "out_iret:" 레이블부터 실행을 재개한다.
 *
 * 주의: 이 함수 내부에서는 스택(지역변수)을 사용하면 안 된다.
 *       컨텍스트 스위칭 도중 스택이 바뀌기 때문이다.
 * ============================================================ */
static void
thread_launch (struct thread *th) {
	uint64_t tf_cur = (uint64_t) &running_thread ()->tf;
	uint64_t tf = (uint64_t) &th->tf;
	ASSERT (intr_get_level () == INTR_OFF);

	/* 레지스터 저장 및 스위칭 로직 (인라인 어셈블리).
	 *
	 * 1단계: 현재 레지스터를 tf_cur(현재 스레드의 인터럽트 프레임)에 저장
	 * 2단계: rip를 "out_iret" 레이블 주소로 설정
	 *        -> 이 스레드가 다시 돌아오면 out_iret부터 실행
	 * 3단계: do_iret(tf)를 호출하여 새 스레드로 전환
	 *        -> 새 스레드의 레지스터가 복원되고 실행 시작
	 */
	__asm __volatile (
			/* 사용할 레지스터를 임시 보관 */
			"push %%rax\n"
			"push %%rbx\n"
			"push %%rcx\n"
			/* 입력값 로드 */
			"movq %0, %%rax\n"          /* rax = tf_cur (저장할 위치) */
			"movq %1, %%rcx\n"          /* rcx = tf (복원할 위치) */
			/* 현재 레지스터를 tf_cur에 저장 */
			"movq %%r15, 0(%%rax)\n"
			"movq %%r14, 8(%%rax)\n"
			"movq %%r13, 16(%%rax)\n"
			"movq %%r12, 24(%%rax)\n"
			"movq %%r11, 32(%%rax)\n"
			"movq %%r10, 40(%%rax)\n"
			"movq %%r9, 48(%%rax)\n"
			"movq %%r8, 56(%%rax)\n"
			"movq %%rsi, 64(%%rax)\n"
			"movq %%rdi, 72(%%rax)\n"
			"movq %%rbp, 80(%%rax)\n"
			"movq %%rdx, 88(%%rax)\n"
			"pop %%rbx\n"              /* 저장했던 rcx 복원 */
			"movq %%rbx, 96(%%rax)\n"
			"pop %%rbx\n"              /* 저장했던 rbx 복원 */
			"movq %%rbx, 104(%%rax)\n"
			"pop %%rbx\n"              /* 저장했던 rax 복원 */
			"movq %%rbx, 112(%%rax)\n"
			"addq $120, %%rax\n"       /* 세그먼트 레지스터 영역으로 이동 */
			"movw %%es, (%%rax)\n"     /* es 저장 */
			"movw %%ds, 8(%%rax)\n"    /* ds 저장 */
			"addq $32, %%rax\n"        /* iret 프레임 영역으로 이동 */
			"call __next\n"            /* 현재 rip를 스택에 push */
			"__next:\n"
			"pop %%rbx\n"              /* rbx = 현재 rip (__next 주소) */
			"addq $(out_iret -  __next), %%rbx\n"  /* rbx = out_iret 주소 */
			"movq %%rbx, 0(%%rax)\n"   /* rip = out_iret (복귀 지점) */
			"movw %%cs, 8(%%rax)\n"    /* cs 저장 */
			"pushfq\n"
			"popq %%rbx\n"
			"mov %%rbx, 16(%%rax)\n"   /* eflags 저장 */
			"mov %%rsp, 24(%%rax)\n"   /* rsp 저장 */
			"movw %%ss, 32(%%rax)\n"   /* ss 저장 */
			"mov %%rcx, %%rdi\n"       /* rdi = tf (do_iret의 인자) */
			"call do_iret\n"           /* 새 스레드로 전환! */
			"out_iret:\n"              /* <- 이 스레드가 다시 돌아오는 지점 */
			: : "g"(tf_cur), "g" (tf) : "memory"
			);
}

/* Schedules a new process. At entry, interrupts must be off.
 * This function modify current thread's status to status and then
 * finds another thread to run and switches to it.
 * It's not safe to call printf() in the schedule().
 *
 * 스케쥴링은 살아 있는 다른 스레드로 넘어가는 안전한 지점. 이 때 죽은 스레드를 정리하기 가장 자연스럽고 안전한 시점임.
 * */
static void
do_schedule(int status) {
	// 인터럽트 허용 x, 현재 스레드가 실행 중인 상태에서
	ASSERT (intr_get_level () == INTR_OFF);
	ASSERT (thread_current()->status == THREAD_RUNNING);
	/* 죽은 스레드 청소
	 * destruction_req가 비어있지 않으면,
	 * 맨 앞의 list_elem을 하나 꺼내서 해당 elem을 가지는 스레드를 victim으로 설정. 그 스레드가 차지하던 4kB페이지 전체 반납
	 */
	while (!list_empty (&destruction_req)) {
		struct thread *victim =
			list_entry (list_pop_front (&destruction_req), struct thread, elem);
		palloc_free_page(victim);
	}
	// 현재 스레드 상태 변경
	thread_current ()->status = status;
	// 다음 스레드로 전환
	schedule ();
}
static void
schedule (void) {
	struct thread *curr = running_thread ();
	struct thread *next = next_thread_to_run ();

	ASSERT (intr_get_level () == INTR_OFF);
	ASSERT (curr->status != THREAD_RUNNING);
	ASSERT (is_thread (next));

	/* 다음 스레드를 RUNNING으로 표시한다. */
	next->status = THREAD_RUNNING;

	/* 새 타임 슬라이스를 시작한다.
	 * thread_tick()에서 이 값이 TIME_SLICE에 도달하면 선점한다. */
	thread_ticks = 0;

#ifdef USERPROG
	/* 유저 프로세스의 페이지 테이블을 활성화한다. (Project 2) */
	process_activate (next);
#endif

	if (curr != next) {
		/* 현재 스레드가 DYING이면 해제 대기열에 등록한다.
		 * 단, initial_thread(main)는 해제하면 안 된다.
		 * 이 시점에서 curr의 스택은 아직 사용 중이므로
		 * 즉시 해제하지 않고 대기열에만 넣는다. */
		if (curr && curr->status == THREAD_DYING && curr != initial_thread) {
			ASSERT (curr != next);
			list_push_back (&destruction_req, &curr->elem);
		}

		/* 컨텍스트 스위칭!
		 * 현재 레지스터를 curr의 tf에 저장하고,
		 * next의 tf를 복원하여 next의 코드를 실행한다. */
		thread_launch (next);
	}
}

/* ============================================================
 * allocate_tid -- 새 스레드에 고유한 tid를 할당
 *
 * 정적 변수 next_tid를 1씩 증가시키며 반환한다.
 * tid_lock으로 보호하여 동시 호출 시에도 중복되지 않는다.
 * ============================================================ */
static tid_t
allocate_tid (void) {
	static tid_t next_tid = 1;
	tid_t tid;

	lock_acquire (&tid_lock);
	tid = next_tid++;
	lock_release (&tid_lock);

	return tid;
}

void
thread_current_sleep(void){
	struct thread *curr = thread_current();
	enum intr_level old_level;

	old_level = intr_disable();

	if (list_empty(&sleep_list))
	{
		list_push_front(&sleep_list, &(curr->elem));
	}
	else
	{
		list_insert_ordered(&sleep_list, &(curr->elem), wake_tick_less, &(curr->wake_tick));
	}

	thread_block();
	intr_set_level(old_level);
}

bool
wake_tick_less(const struct list_elem *a_, const struct list_elem *b_, void *aux)
{
	const struct thread *a = list_entry(a_, struct thread, elem);
	const struct thread *b = list_entry(b_, struct thread, elem);

	return a->wake_tick < b->wake_tick;
}

void
thread_wake(int64_t tick_now){
	if (list_empty(&sleep_list))
	{
		return;
	}

	// ASSERT(intr_get_level() == INTR_OFF);

	struct list_elem *curr = list_front(&sleep_list);
	while (curr != &(sleep_list.tail))
	{
		struct thread *curr_thread = list_entry(curr, struct thread, elem);
		struct list_elem *next = curr->next;
		if (curr_thread->wake_tick > tick_now)
		{
			break;
		}
		list_remove(curr);
		thread_unblock(curr_thread);
		curr = next;
	}
}
