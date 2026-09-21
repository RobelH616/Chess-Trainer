# --- engine + Python module (GCC on Linux) ---
FROM python:3.12-slim AS engine
RUN apt-get update && apt-get install -y --no-install-recommends build-essential cmake git && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY server/requirements.txt server/requirements.txt
RUN pip install --no-cache-dir -r server/requirements.txt
COPY engine engine
RUN mkdir -p server/coach_server && cmake -S engine -B build -DCMAKE_BUILD_TYPE=Release -DCOACH_NATIVE=OFF \
      -DCOACH_TESTS=OFF -DCOACH_PYTHON=ON -DPython_EXECUTABLE=$(which python) \
 && cmake --build build -j

# --- web app ---
FROM node:22-slim AS web
WORKDIR /web
COPY web/package.json web/package-lock.json ./
RUN npm ci
COPY web .
RUN npm run build

# --- runtime ---
FROM python:3.12-slim
WORKDIR /app
COPY server/requirements.txt server/requirements.txt
RUN pip install --no-cache-dir -r server/requirements.txt
COPY server server
COPY --from=engine /src/server/coach_server/_coach*.so server/coach_server/
COPY --from=engine /src/build/coach_uci engine/build/coach_uci
COPY --from=web /web/dist web/dist
ENV COACH_DB=/data/coach.db PYTHONPATH=/app/server
VOLUME /data
EXPOSE 8000
CMD ["uvicorn", "coach_server.app:create_app", "--factory", "--host", "0.0.0.0", "--port", "8000"]
