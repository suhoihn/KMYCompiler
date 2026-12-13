#include <assert.h>
#include <stdint.h>
#include <stddef.h>

typedef void (*KMYDestructor)(void *value);

void *kmy_rc_alloc(int64_t payloadSize, KMYDestructor destructor);
void kmy_rc_retain(void *value);
void kmy_rc_release(void *value);

#ifdef KMY_RC_TEST_HOOKS
#include <setjmp.h>
#include <stdlib.h>

static jmp_buf expectedAbort;
static int checkingGuard;
static int failAllocation;
static void *lastAllocation;

void *kmy_test_malloc(size_t size) {
    if (failAllocation) return NULL;
    lastAllocation = malloc(size);
    return lastAllocation;
}

_Noreturn void kmy_test_abort(void) {
    if (!checkingGuard) abort();
    longjmp(expectedAbort, 1);
}

static void check_destructor_reentry(KMYDestructor destructor) {
    void *value = kmy_rc_alloc(0, destructor);
    assert(value != NULL);

    if (setjmp(expectedAbort) == 0) {
        checkingGuard = 1;
        kmy_rc_release(value);
        assert(0 && "A destructor operating on its zero-count payload must abort");
    }

    checkingGuard = 0;
    // The abort interrupted the final release before it could free the header.
    free(lastAllocation);
    lastAllocation = NULL;
}
#endif

static int destructorCalls = 0;

// Confirms that destruction runs once and can still inspect the live payload.
static void test_destructor(void *value) {
    int64_t *payload = value;
    assert(*payload == 42);
    destructorCalls++;
}

int main(void) {
    // Null handles are valid no-ops for nullable shared values.
    kmy_rc_retain(NULL);
    kmy_rc_release(NULL);

    // Invalid negative sizes fail without attempting an allocation.
    assert(kmy_rc_alloc(-1, NULL) == NULL);

    void *empty = kmy_rc_alloc(0, NULL);
    assert(empty != NULL);
    kmy_rc_release(empty);

    int64_t *value = kmy_rc_alloc(sizeof(int64_t), test_destructor);
    assert(value != NULL);
    int64_t *other = kmy_rc_alloc(sizeof(int64_t), test_destructor);
    assert(other != NULL && other != value);

    // RC payload storage is intentionally uninitialized, like malloc. Assign
    // before reading it; constructors/initializers own payload initialization.
    *value = 42;
    *other = 42;

    kmy_rc_retain(value);       // strong count: 1 -> 2
    kmy_rc_release(other);      // independent owner: 1 -> 0
    assert(destructorCalls == 1);

    kmy_rc_release(value);      // strong count: 2 -> 1
    assert(destructorCalls == 1);

    kmy_rc_release(value);      // strong count: 1 -> 0, then destroy
    assert(destructorCalls == 2);

#ifdef KMY_RC_TEST_HOOKS
    failAllocation = 1;
    assert(kmy_rc_alloc(8, NULL) == NULL);
    failAllocation = 0;
    check_destructor_reentry(kmy_rc_retain);
    check_destructor_reentry(kmy_rc_release);
#endif

    // `value` is dangling after the final release and must not be read again.
    return 0;
}
