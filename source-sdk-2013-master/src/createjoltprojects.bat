@echo off
rem Generate the Source SDK 2013 MP x64 Jolt backend solution.
rem 生成 Source SDK 2013 MP x64 Jolt 后端解决方案。
devtools\bin\vpc.exe /hl2mp /define:SOURCESDK +jolt_sdk2013 /mksln jolt.sln
