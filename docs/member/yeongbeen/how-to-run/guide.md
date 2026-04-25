# 실행 방법

```bash
cd /workspaces/wk09_1/pintos/threads

make

cd build

# pintos 명령어 인식이 안 되는 경우 경로 설정
source /workspaces/wk09_1/pintos/activate
```

# 실행 로그 확인

```bash
pintos -- -q run alarm-single
```

# printf 출력 확인

```bash
cd /workspaces/wk09_1/pintos/threads

make

cd build

pintos -- -q run alarm-single
```

`printf`를 추가한 뒤에는 반드시 다시 `make` 해야 한다.

출력이 안 보이면 아래를 확인한다.

- `printf("...\n");` 처럼 줄바꿈을 넣었는지 확인
- `pintos` 명령을 반드시 `build` 디렉터리에서 실행했는지 확인
- `os.dsk cannot be temporal.` 오류가 나오면 현재 디렉터리에 `os.dsk`가 없는 상태이므로 `make`를 다시 실행
- 디버깅용 `printf`는 `make check` 전에 제거

# 테스트 통과 여부 확인

```bash
# 개별 테스트 확인
make tests/threads/alarm-single.result

cat tests/threads/alarm-single.result

# 전체 테스트 확인
make check
```

# alarm 테스트 묶음 실행

```bash
cd /Users/choeyeongbin/wk09_1
bash scripts/run-alarm-tests.sh
```
