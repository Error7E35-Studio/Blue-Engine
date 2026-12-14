# Blue Engine · 한국어

Blue Engine은 Error7E35 Studio가 개발하는 Source 엔진 기반의 실험적 현대화 프로젝트입니다. **기존 Source 게임 코드(`client.dll` / `server.dll`)의 인터페이스 의미는 유지하면서, 그 아래의 엔진·렌더러·물리·런타임을 교체합니다.**

**아키텍처 경계** — `betest.exe` → `launcher.dll` → `Engine.dll` 3단계 부팅; `Bridge.dll`이 Source SDK 인터페이스를 네이티브 Blue API로 변환하므로 게임 DLL을 거의 수정 없이 실행할 수 있습니다.
**엔진 계층** — 자체 ECS 런타임과 tier0, bgfx 렌더링(DX11 / DX12 / OpenGL / Vulkan), Jolt 물리(VPhysics-Jolt 경유), NUMA 인식 job 런타임.
**상태** — 현재 Developer Beta 3(개발 중)이며 개발·테스트 전용입니다. 저장소에는 게임 에셋이나 사전 빌드된 게임 콘텐츠가 포함되지 않으며, 빌드에는 Source SDK Base 2013 Multiplayer 런타임과 Half-Life 2 에셋을 직접 준비해야 합니다.

**Developer Beta 3 · 32300**

## Windows x64 로컬 설정

사용 권한이 있는 Steam 설치본에서 Source SDK Base 2013 Multiplayer(App ID `243750`)와 Half-Life 2를 준비합니다. SDK 버전과 아키텍처는 Blue Engine 빌드와 일치해야 합니다.

1. Source SDK Base 2013 Multiplayer의 로컬 설치 폴더를 열고 `bin`의 필요한 런타임 파일을 Blue Engine의 `Windows\bin`으로 복사합니다. 디렉터리 구조를 보존하고 기존 파일은 건너뜁니다. SDK에서 `bin\x64`를 사용한다면 런처의 DLL 검색 경로를 확인하고 x86과 x64 DLL을 구분합니다.
2. 같은 SDK 설치 루트에서 `platform` 폴더 전체를 Blue Engine의 `Windows\platform`으로 복사합니다. `Windows\bin`과 같은 위치에 두고 하위 폴더 구조를 유지합니다.
3. Half-Life 2 설치본의 `hl2` 폴더에서 필요한 게임 리소스를 `Windows\betest\custom\hl2\`에 복사합니다. 각 `*_dir.vpk`는 대응되는 모든 데이터 분할 파일과 같은 폴더에 둡니다. 개별 리소스는 `materials`, `models`, `sound`, `maps` 등의 구조를 유지합니다. 다른 게임의 맵은 해당 게임의 설치본에서 가져옵니다.
4. Steam을 시작하고 `Windows` 폴더에서 `betest.exe`를 실행합니다. DLL이 없다는 오류가 나면 아키텍처와 검색 경로를 확인합니다. OpenAL 등의 추가 의존성은 지원되는 빌드나 공식 배포처에서 구합니다.

Steam에서 복사한 파일은 로컬 설정용입니다. Blue Engine을 배포할 때는 해당 파일을 넣기 전의 패키지를 사용하세요. 재조립 후 실행은 아직 검증하지 않았습니다.

## 소스에서 빌드

Windows에서는 Visual Studio 2022에서 `everything.sln`을 열고 `Release | x64`를 선택합니다. BPC는 독립 실행형 Qt 프로젝트 생성기입니다. Apple Silicon용 CMake 프리셋은 이식 가능한 엔진 코어를 대상으로 합니다. 그래픽 런타임 지원 범위는 기본 README를 참고하세요.

## 라이선스

Blue Engine 자체 코드는 상업적 이용을 제한하는 조건으로 소스가 공개됩니다. Source SDK, Valve 조건이 적용되는 Bridge의 일부, 그 밖의 타사 구성 요소는 각각의 라이선스를 따릅니다. 라이선스 원문을 기준으로 합니다.

[기본 README](../../README.md) · [BPC 문서](../../tools/bpc/README.md) · [프로젝트 라이선스](../../LICENSE.txt) · [라이선스 적용 범위](../../LICENSING.md) · [타사 고지](../../THIRD_PARTY_NOTICES.md)
