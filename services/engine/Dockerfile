# Job API + DSP worker image. Build context: repository root.
FROM python:3.12-slim-bookworm

RUN apt-get update \
 && apt-get install -y --no-install-recommends ffmpeg libsndfile1 \
 && rm -rf /var/lib/apt/lists/*

ENV PYTHONDONTWRITEBYTECODE=1 PYTHONUNBUFFERED=1 \
    OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 MKL_NUM_THREADS=1 \
    NUMBA_CACHE_DIR=/tmp/numba-cache

WORKDIR /app
COPY packages/dsp /app/packages/dsp
COPY services/engine /app/services/engine
RUN pip install --no-cache-dir /app/packages/dsp /app/services/engine

RUN useradd --create-home --uid 10001 lab && mkdir -p /data/storage && chown -R lab /data
USER lab
ENV LOCAL_STORAGE_DIR=/data/storage
EXPOSE 8000
CMD ["uvicorn", "souqlab_server.api:app", "--host", "0.0.0.0", "--port", "8000"]
