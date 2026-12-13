#include <stddef.h>
#include <stdlib.h>

void *kmy_test_malloc(size_t size);
_Noreturn void kmy_test_abort(void);

#define malloc kmy_test_malloc
#define abort kmy_test_abort
