#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Clang as a function. A PS5 app can start no other program, so the compiler runs on the app's own threads. */

/* Once, before any other thread uses the compiler. args: the options of `clang -cc1`, without the input and the output.
   LLVM's own options (those after -mllvm) belong to the whole program, so they are read here. fatal is told why LLVM gives up;
   the program ends when it returns. */
void compiler_begin(const char *const *args, int count, void (*fatal)(const char *why));

/* Compiles source, a file, or the C in text if that is not NULL (text[text_size] has to be 0; source is then only its name), into an object that the caller frees with compiler_free. Several threads may do this at once; each needs a
   stack of 16 MB (Clang itself is content with 8). 1, or 0 with the compiler's messages in why. */
int compiler_run(const char *const *args, int count, const char *source, const char *text, size_t text_size,
                 char **object, size_t *size, char *why, size_t why_size);
void compiler_free(char *object);

#ifdef __cplusplus
}
#endif
