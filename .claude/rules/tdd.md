# Test-Driven Development (TDD)

**CRITICAL:** All new features MUST follow TDD workflow. Write tests first, then implementation.

## TDD Workflow (5 Steps)

### 1. Write Tests First
- Define expected behavior in tests
- Cover happy path and edge cases
- Include error handling scenarios

### 2. Run Tests - Confirm Failure
- Tests MUST fail initially (red)
- Verifies tests are actually testing something
- Proves feature doesn't exist yet

### 3. Commit Tests Separately
- Commit failing tests before implementation
- Message: "Add tests for [feature]"
- Creates clear TDD history

### 4. Implement Code to Pass Tests
- Write minimal code to make tests pass (green)
- Follow repo-specific patterns
- Refactor for quality after tests pass

### 5. Confirm Passing
- Tests now pass (green)
- Coverage maintained or improved
- All CI checks pass

## Why TDD?

- **Prevents regressions**: Tests catch breaking changes
- **Documents behavior**: Tests show how code should work
- **Better design**: Writing tests first leads to more testable code
- **Confidence**: Green tests mean code works as expected

## TDD Examples by Repository

### Backend (Go)

```bash
# 1. Write test first
cat > go-core/internal/yourpackage/handler_test.go << 'EOF'
package yourpackage_test

import (
    "net/http"
    "net/http/httptest"
    "testing"
)

func TestHandlerHappyPath(t *testing.T) {
    req := httptest.NewRequest("GET", "/api/v1/resource", nil)
    w := httptest.NewRecorder()
    handler.ServeHTTP(w, req)
    if w.Code != http.StatusOK {
        t.Errorf("expected 200, got %d", w.Code)
    }
}

func TestHandlerErrorCase(t *testing.T) {
    req := httptest.NewRequest("GET", "/api/v1/resource/invalid", nil)
    w := httptest.NewRecorder()
    handler.ServeHTTP(w, req)
    if w.Code != http.StatusNotFound {
        t.Errorf("expected 404, got %d", w.Code)
    }
}
EOF

# 2. Confirm test fails
cd go-core && go test ./internal/yourpackage/ -v
# Expected: FAIL (feature doesn't exist yet)

# 3. Commit failing test
git add internal/yourpackage/handler_test.go
git commit -m "Add tests for yourpackage handler"

# 4. Implement feature
# ... write code in go-core/internal/yourpackage/handler.go ...

# 5. Verify test passes
go test ./internal/yourpackage/ -v -race
# Expected: PASS
```

### Plugin (C++)

```bash
# 1. Write integration test first
cat > tests/test_new_endpoint.sh << 'EOF'
#!/bin/bash
response=$(curl -s http://localhost:32322/api/plugin/new-endpoint)
if [[ $response == *"expected"* ]]; then
    echo "✅ Test passed"
else
    echo "❌ Test failed"
    exit 1
fi
EOF
chmod +x tests/test_new_endpoint.sh

# 2. Confirm test fails
./tests/test_new_endpoint.sh
# Expected: ❌ Test failed (endpoint doesn't exist yet)

# 3. Commit failing test
git add tests/test_new_endpoint.sh
git commit -m "Add tests for new-endpoint"

# 4. Implement feature in FPPStreamPlugin.cpp
# ... write C++ code ...
make clean && make

# 5. Verify test passes
./tests/test_new_endpoint.sh
# Expected: ✅ Test passed
```

### iOS (React Native)

```bash
# 1. Write test first
cat > __tests__/services/newFeature.test.ts << 'EOF'
import { newFeature } from '../../src/services/newFeature';

describe('newFeature', () => {
  it('should handle valid input', () => {
    const result = newFeature(validInput);
    expect(result).toEqual(expectedOutput);
  });

  it('should throw on invalid input', () => {
    expect(() => newFeature(invalidInput)).toThrow('Invalid input');
  });
});
EOF

# 2. Confirm test fails
npm test -- __tests__/services/newFeature.test.ts
# Expected: FAIL (feature doesn't exist yet)

# 3. Commit failing test
git add __tests__/services/newFeature.test.ts
git commit -m "Add tests for newFeature"

# 4. Implement feature
# ... write code in src/services/newFeature.ts ...

# 5. Verify test passes
npm test -- __tests__/services/newFeature.test.ts
# Expected: PASS
```

## Enforcement

- PRs without tests for new features will be **rejected**
- Coverage thresholds enforced:
  - Backend (Go): ≥80% on new packages
  - Plugin: ≥72%
  - iOS: ≥60%
- Tests must be **meaningful**, not just for coverage
- TDD workflow must be followed (tests committed separately)

## Red → Green → Refactor

The TDD cycle:
1. **Red**: Write failing test
2. **Green**: Make it pass with minimal code
3. **Refactor**: Improve code while keeping tests green

This cycle ensures:
- You always know if code works (tests pass)
- You don't over-engineer (minimal code to pass)
- You can refactor safely (tests catch breakage)
