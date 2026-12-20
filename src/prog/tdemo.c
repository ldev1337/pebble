#include "ulib.h"
/* threads + semaphores demo: 3 workers share a counter protected by a mutex(sem), main joins them
 */
static volatile int mutex = 1, counter, done_sem;
static void worker(void *arg) {
    int id = (int)(long)arg;
    for (int i = 0; i < 1000; i++) {
        sem_wait(&mutex);
        int c = counter;
        if (i % 100 == 0) yield();
        counter = c + 1;
        sem_post(&mutex);
    }
    printf("worker %d (tid %d) done\n", id, gettid());
    sem_post(&done_sem);
}
int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    int tids[3];
    for (int i = 0; i < 3; i++) tids[i] = thread_create(worker, (void *)(long)i);
    for (int i = 0; i < 3; i++) sem_wait(&done_sem);
    for (int i = 0; i < 3; i++) thread_join(tids[i]);
    printf("counter = %d (expected 3000)\n", counter);
    return counter == 3000 ? 0 : 1;
}
