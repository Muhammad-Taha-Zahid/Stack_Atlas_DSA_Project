FROM python:3.12-slim

RUN apt-get update && apt-get install -y --no-install-recommends g++ cmake make git ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY cpp ./cpp
RUN cmake -S cpp -B build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build --target build_index

RUN pip install --no-cache-dir fastapi uvicorn

COPY python ./python
COPY data/sample ./data/sample

# the index is built from the sample data when the image is built
RUN build/build_index --docs data/sample/docs.tsv --out index

ENV STACKATLAS_BIN=/app/build/build_index
ENV STACKATLAS_INDEX=/app/index
ENV STACKATLAS_DOCS=/app/data/sample/docs.tsv

WORKDIR /app/python
CMD ["sh", "-c", "uvicorn api.main:app --host 0.0.0.0 --port ${PORT:-8000}"]