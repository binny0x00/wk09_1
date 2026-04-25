# Codex로 VS Code Pintos 디버깅 세팅시키기

팀원이 각자 노트북에서 이 저장소를 열고, Codex에게 아래 요청문을 그대로 보내면
VS Code + Dev Container + Pintos + GDB 디버깅 설정을 자동으로 맞추게 할 수 있다.

## 전제 조건

- Docker Desktop이 설치되어 있어야 한다.
- VS Code에서 Dev Containers 확장을 사용할 수 있어야 한다.
- 저장소 루트가 현재 워크스페이스여야 한다.
- 팀원이 Codex에서 이 저장소를 연 상태여야 한다.

## Codex에 그대로 보내는 요청문

아래 문장을 그대로 복사해서 Codex에 보낸다.

```text
지금 이 저장소에서 VS Code로 Pintos를 F5 디버깅할 수 있게 세팅해줘.

조건:
- Dev Container 안에서 동작해야 해
- C/C++ 확장 기준으로 launch.json, tasks.json을 만들어줘
- F5를 누르면 make 후에 pintos --gdb로 실행하고 GDB attach까지 되게 해줘
- threads, userprog, vm 각각 디버그 구성을 만들어줘
- PATH 문제 없이 pintos 명령을 바로 쓸 수 있게 devcontainer 설정도 맞춰줘
- 팀원이 그대로 따라 할 수 있게 README나 별도 md 문서에 사용법도 적어줘
- 하드코딩된 예전 워크스페이스 경로가 있으면 현재 워크스페이스 기준으로 고쳐줘

그리고 설정 후에는 다음도 확인해줘:
- scripts에 실행 스크립트가 필요하면 추가
- JSON 문법과 스크립트 문법 검증
- 브레이크포인트가 안 먹기 쉬운 원인도 문서에 적기
```

## Codex가 보통 만들어야 하는 결과물

아래 파일들이 생기거나 수정되면 정상이다.

- `.vscode/launch.json`
- `.vscode/tasks.json`
- `.vscode/settings.json`
- `scripts/pintos-gdb-server.sh`
- `.devcontainer/devcontainer.json`
- `.devcontainer/Dockerfile`
- `README.md` 또는 별도 가이드 문서

## 팀원이 적용 후 직접 확인할 것

### 1. 컨테이너 다시 열기

VS Code에서 아래 중 하나를 실행한다.

- `Dev Containers: Reopen in Container`
- 이미 열려 있으면 `Dev Containers: Rebuild Container`

### 2. F5로 디버깅 시작

1. `F5`
2. 디버그 구성 선택
   - `Pintos: threads`
   - `Pintos: userprog`
   - `Pintos: vm`
3. 테스트 이름 입력
   - 예: `alarm-zero`
   - 파일명인 `alarm-zero.c`를 넣으면 안 된다

### 3. 정상 동작 기준

터미널 또는 로그에 아래처럼 보여야 한다.

```text
Kernel command line: -q run alarm-zero
```

아래처럼 `-- -q run ...` 이 보이면 task 인자 구성이 잘못된 것이다.

```text
Kernel command line: -- -q run alarm-zero
```

## 브레이크포인트가 안 먹을 때 체크

- Dev Container 안에서 실행했는지 확인
- 테스트 이름에 `.c`를 붙이지 않았는지 확인
- `threads` 디버깅인데 `userprog` 구성을 고르지 않았는지 확인
- 테스트 코드보다 커널 코드에 먼저 브레이크포인트를 걸었는지 확인
- 설정을 바꾼 뒤 `Developer: Reload Window`를 했는지 확인
- 그래도 이상하면 `Dev Containers: Rebuild Container`

## 추천 첫 브레이크포인트

처음 확인할 때는 아래 위치가 무난하다.

- `pintos/devices/timer.c`의 `timer_sleep`
- `pintos/threads/thread.c`의 `thread_unblock`
- `pintos/threads/thread.c`의 `schedule`

## 공유 방식

가장 안전한 공유 방법은 설정 파일을 저장소에 커밋하는 것이다.
그러면 팀원은 최신 코드를 pull 한 뒤 컨테이너만 다시 열면 된다.

## 메모

이 문서는 "각자 로컬 노트북에서 Codex에게 같은 작업을 맡길 때" 쓰는 공유용 가이드다.
이미 설정이 잘 된 저장소를 팀 전체가 같이 쓰는 상황이면, 이 문서보다 설정 파일 자체를 커밋해 공유하는 편이 더 낫다.
