# Run ONLY after Terminal 3 finishes generating results/bench_summary.csv and PNG charts
$ErrorActionPreference = "Stop"
Set-Location "D:\2.MyProjects\distributed-tx-kv"

Write-Host "=== Staging CausalKV v1.0.0 Release ===" -ForegroundColor Cyan
git status -s

git add .github/ .gitignore CMakeLists.txt CITATION.cff Dockerfile LICENSE README.md RELEASE_NOTES_v1.0.0.md
git add docs/ include/ src/ scripts/ results/ data/.gitkeep

git commit -m "release: v1.0.0 — Twitter Twemcache benchmarks, Docker GHCR, CMake, CI"
git tag -a v1.0.0 -m "CausalKV-Distributed-Store v1.0.0 (OSDI '20 Twemcache Trace)"
git push origin main --tags

Write-Host "=== Pushed v1.0.0 to GitHub ===" -ForegroundColor Green
