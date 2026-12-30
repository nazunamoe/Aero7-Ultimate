# Aero7 Ultimate · v0.2.0

Windows 11의 표준 제목 표시줄에 Windows 7 Aero 느낌의 유리 효과를 시도하는 Windhawk 모드입니다. 현재 대상은 Windows 정보 창(`winver.exe`)입니다.

## 설치와 비교

1. Windows 11 22H2 이상에서 설정 → 개인 설정 → 색 → 투명 효과를 켭니다.
2. 기존 Windows 정보 창을 닫고 Windhawk 편집기에서 [소스](aero7-ultimate.wh.cpp) 전체를 붙여넣습니다. 버전이 0.2.0인지 확인한 뒤 컴파일하고 활성화합니다.
3. Win+R에서 `winver`를 실행합니다. 밝고 어두운 영역이 있는 배경 위로 창을 옮긴 다음 마우스를 놓고 활성 상태의 제목 표시줄을 비교합니다.
4. 모드 설정에서 **아크릴 제목 표시줄**을 끄면 진한 파란색과 흰 글자로 전환됩니다. 설정을 저장하면 모드가 다시 로드됩니다.
5. 창을 열어 둔 채 모드를 끄고 이전 상태로 돌아오는지 확인합니다. 원래 속성을 읽지 못한 경우 시스템 기본값으로 복원합니다.

## 동작과 한계

- [DWM 시스템 배경](https://learn.microsoft.com/windows/win32/api/dwmapi/ne-dwmapi-dwm_systembackdrop_type)의 Desktop Acrylic을 요청합니다. 기본 제목 표시줄과 글자 색상은 Windows가 정하고 테두리는 청색으로 설정합니다. 창 본문에는 별도로 효과를 그리지 않습니다.
- 아크릴 설정 요청이 실패하면 단색을 시도합니다. 요청이 성공해도 Windows가 투명 효과, 절전 상태, 창 활성 여부 등에 따라 불투명하게 표시할 수 있습니다. 고대비 모드에서는 새 창에 적용하지 않습니다.
- Windows 7 고유의 반사광, 버튼, 블러 강도 조절은 미구현입니다. v0.2.0은 Windows 실기 확인 전입니다.
- 로그에서 `attr=38`은 배경, `set=0x00000000`은 설정 성공입니다. `mode=acrylic` 또는 `mode=solid`는 선택된 경로입니다. DBWIN 충돌 시 디버그 출력 수집기는 하나만 사용하세요.

## 개발

`python3 tests/check.py`로 g++ 기반 모의 창 테스트를 실행합니다. 버전별 변경 사항은 [변경 기록](CHANGELOG.md)과 Git 태그에 남깁니다.
