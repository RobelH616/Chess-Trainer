@echo off
rem Double-click to run Chess Coach, then open http://127.0.0.1:8000
cd /d "%~dp0server"
set COACH_DB=%~dp0data\dev.db
start "" http://127.0.0.1:8000
"%~dp0.venv\Scripts\python.exe" -m uvicorn coach_server.app:create_app --factory --host 127.0.0.1 --port 8000
pause
