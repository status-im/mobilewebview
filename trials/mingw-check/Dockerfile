FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
      mingw-w64 g++-mingw-w64-x86-64-posix cmake ninja-build python3 python3-pip git ca-certificates p7zip-full qt6-base-dev-tools qt6-declarative-dev-tools \
  && rm -rf /var/lib/apt/lists/*
RUN pip install --break-system-packages --quiet "git+https://github.com/miurahr/aqtinstall@4c759852b1108cc801d8e24979136b895b5155d4" \
  && python3 -m aqt install-qt windows desktop 6.12.1 win64_mingw -O /qt -m qtwebchannel \
  && ls /qt/6.12.1
