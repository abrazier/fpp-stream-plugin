# Pre-PR Checklist - FPP Plugin

Complete this checklist **before pushing your branch**. If any item fails, fix it first.

## 1. Tests
- [ ] **TDD workflow followed** - Tests written first, committed separately
- [ ] **All tests pass**: `./tests/run_tests.sh`
- [ ] **Coverage ≥72%** - Check test output for pass rate
- [ ] **New endpoints have tests** - HTTP endpoints, file lifecycle, security
- [ ] **Tests are meaningful** - Not just smoke tests

## 2. Build & Compilation
- [ ] **Clean build passes**: `make clean && make`
- [ ] **No compiler warnings** - Fix all warnings with `-Wall -Wextra`
- [ ] **Plugin loads in FPP** - Test with actual FPP instance
- [ ] **No segfaults** - Run basic operations without crashes

## 3. Code Quality
- [ ] **RAII used** - No raw pointers, use `std::unique_ptr`, `std::lock_guard`
- [ ] **Error handling** - Check all syscalls (`stat`, `fopen`, `curl_easy_perform`)
- [ ] **No magic numbers** - Use named constants
- [ ] **Comments on complex logic** - Explain "why", not "what"

## 4. FPP Integration
- [ ] **Deferred processing** - No blocking calls in callbacks or inotify handlers
- [ ] **No FileMonitor calls from callbacks** - Prevents deadlock
- [ ] **Throttled MultiSync** - ≤4 packets/sec (250ms interval)
- [ ] **Proper logging** - Use LogInfo/LogErr/LogDebug appropriately

## 5. Performance
- [ ] **No P1-P3 issues** - Check `@.claude/rules/code-review.md`
  - P1: No `sleep()` in event loop
  - P2: No triple file I/O
  - P3: No nested mutex locks in loops
- [ ] **Efficient data structures** - Use `std::set` for lookups, not `std::vector`
- [ ] **Locks outside loops** - Don't acquire mutex N times
- [ ] **No repeated syscalls** - Cache `stat()` results

## 6. Security
- [ ] **Path validation** - All paths checked with `isValidPath()`
- [ ] **No path traversal** - Check for ".." in paths
- [ ] **Input validation** - JSON size limits, URL validation
- [ ] **No S1-S4 issues** - Check `@.claude/rules/security.md`

## 7. Memory Management
- [ ] **No memory leaks** - All `new` have `delete`, prefer smart pointers
- [ ] **Cleanup in destructor** - Remove timers, close files, free resources
- [ ] **No dangling pointers** - Check object lifetimes
- [ ] **Thread safety** - Mutex guards on shared data

## 8. Documentation
- [ ] **CLAUDE.md updated** - If adding major features or patterns
- [ ] **README.md updated** - If changing API or setup
- [ ] **Code comments** - Complex algorithms explained
- [ ] **pluginInfo.json updated** - If version or metadata changes

## 9. Git Hygiene
- [ ] **Descriptive commit messages** - Explain what and why
- [ ] **Logical commits** - One feature/fix per commit (when possible)
- [ ] **No merge conflicts** - Rebase on latest main
- [ ] **Co-Authored-By line** - `Co-Authored-By: Claude Sonnet 4.5 <noreply@anthropic.com>`

## 10. CI/CD
- [ ] **All CI checks pass** - Wait for GitHub Actions validation workflow
- [ ] **Shell scripts pass syntax check** - `bash -n script.sh`
- [ ] **No CI workarounds** - Don't merge if validation fails

## Quick Pre-PR Commands

```bash
# Build and test
make clean && make                # Build plugin
./tests/run_tests.sh              # All 54 tests pass

# Check for issues
grep -n "TODO\|FIXME" src/*.cpp   # Review TODOs
grep -n "sleep\|usleep" src/*.cpp # Check for blocking calls

# Git checks
git status                        # No uncommitted changes
git log --oneline -5              # Review recent commits
git diff main                     # Review all changes

# Push and create PR
git push origin feature/your-branch
```

## PR Review Checklist (For Reviewers)

### Code Quality
- [ ] TDD workflow followed (tests committed separately)
- [ ] Tests comprehensive and meaningful
- [ ] No P1-P6 performance issues (see code-review.md)
- [ ] No S1-S4 security issues (see security.md)
- [ ] FPP patterns followed (see plugin.md)

### Critical Issues to Block
- **Missing tests** for new endpoints
- **Performance issues P1-P3** (blocking calls, triple I/O, nested locks)
- **Security issues S1-S4** (path traversal, no validation)
- **Memory leaks** or dangling pointers
- **Deadlock risks** (FileMonitor calls from callbacks)
- **Missing error handling** on syscalls

### Request Changes If
- Tests missing edge cases or error paths
- Code overly complex without justification
- Documentation missing or outdated
- RAII not used (raw pointers, manual memory management)
