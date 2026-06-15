#!/bin/sh
set -e
ROOT="$(cd "$(dirname "$0")" && pwd)"

echo "==> Cross-compiling DotMatrix agent (Mac + Windows)"
docker run --rm -v "$ROOT":/src -w /src golang:1.22 sh -c '
set -e
[ -f go.mod ] || go mod init dotmatrix-agent
go get github.com/grandcat/zeroconf@latest
go get github.com/shirou/gopsutil/v3@latest
go mod tidy
mkdir -p dist
export CGO_ENABLED=0
GOOS=darwin  GOARCH=arm64 go build -ldflags "-s -w" -o dist/dotmatrix-agent-mac-arm64 .
GOOS=darwin  GOARCH=amd64 go build -ldflags "-s -w" -o dist/dotmatrix-agent-mac-amd64 .
GOOS=windows GOARCH=amd64 go build -ldflags "-s -w" -o dist/dotmatrix-agent-windows.exe .
echo "    built:"; ls -la dist
'

if command -v lipo >/dev/null 2>&1; then
	lipo -create "$ROOT"/dist/dotmatrix-agent-mac-arm64 "$ROOT"/dist/dotmatrix-agent-mac-amd64 \
		-output "$ROOT"/dist/dotmatrix-agent-mac 2>/dev/null \
		&& echo "    universal mac binary: dist/dotmatrix-agent-mac"
fi

echo "==> Done. Distributables in agent-x/dist/"
