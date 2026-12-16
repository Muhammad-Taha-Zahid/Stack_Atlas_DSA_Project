# Dockerfile - builds ONE container with the React app, the API, the C++ engine and a small index.
# Owner: Member 3 - Muhammad Asad.  Used by Render (render.yaml).

# ---- stage 1: build the React app into plain files ----
FROM node:22-slim AS frontend
WORKDIR /app/frontend
COPY frontend/package.json ./
RUN npm install
COPY frontend/ ./
RUN npm run build

# ---- stage 2: compile the C++ engine, run the Python web API ----
FROM python:3.12-slim
WORKDIR /app
RUN apt-get update && apt-get install -y --no-install-recommends g++ zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt
COPY . .
COPY --from=frontend /app/frontend/dist ./frontend/dist
RUN g++ -std=c++17 -O2 -pthread programs/stackatlas.cpp -o stackatlas -lz

# Free hosting has 512 MB of memory, so the online demo indexes the small sample in data/sample/:
# data/sample/dump/<site>/Posts.xml.gz for the ten sites (made with tools/make_sample.py), or the
# older single-site Posts_sample.xml.gz if the ten-site sample is not there.
# Word vectors are added if they were committed there.
RUN if [ -d data/sample/dump ]; then ./stackatlas build data/sample/dump; \
    else ./stackatlas build data/sample/Posts_sample.xml.gz --site softwareengineering; fi \
    && (cp data/sample/glove_vectors.npy data/sample/glove_vocab.txt index/ 2>/dev/null || true)

ENV PORT=8000
EXPOSE 8000
CMD ["sh", "-c", "uvicorn api.main:app --host 0.0.0.0 --port ${PORT}"]
