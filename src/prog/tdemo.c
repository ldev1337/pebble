#include "ulib.h"
/* threads + semaphores demo: 3 workers share a counter protected by a mutex(sem), main joins them */
static volatile i32 mutex = 1, counter, done_sem;
static void worker(void *arg){
    i32 id = (i32)(i64)arg;
    for (i32 i = 0; i < 1000; i++) { sem_wait(&mutex); i32 c = counter; if (i % 100 == 0) yield(); counter = c + 1; sem_post(&mutex); }
    printf("worker %d (tid %d) done\n", id, gettid()); sem_post(&done_sem);
}
int main(i32 argc, char **argv){
    (void)argc; (void)argv; i32 tids[3];
    for (i32 i = 0; i < 3; i++) tids[i] = thread_create(worker, (void *)(i64)i);
    for (i32 i = 0; i < 3; i++) sem_wait(&done_sem);
    for (i32 i = 0; i < 3; i++) thread_join(tids[i]);
    printf("counter = %d (expected 3000)\n", counter);
    return counter == 3000 ? 0 : 1;
}
