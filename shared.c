#include "../include/quiz.h"

/* ── Hardcoded question bank (OS / C topic) ─────────────────── */
static const Question QUESTION_BANK[] = {
    {1,"Which scheduling algorithm gives the shortest average waiting time?",
     {"FCFS","SJF","Round Robin","Priority"},1,10},
    {2,"A mutex is used to:",
     {"Share data between processes","Ensure mutual exclusion","Manage memory","Handle I/O"},1,10},
    {3,"Semaphores were introduced by:",
     {"Dijkstra","Knuth","Turing","Hoare"},0,10},
    {4,"A race condition occurs when:",
     {"Memory overflows","Two threads access shared data concurrently","A process starves","A deadlock forms"},1,10},
    {5,"Which POSIX function creates a thread?",
     {"fork()","pthread_create()","exec()","clone()"},1,10},
    {6,"Deadlock requires which four conditions?",
     {"Starvation,Aging,Priority,Preemption",
      "Mutual Exclusion,Hold & Wait,No Preemption,Circular Wait",
      "Thrashing,Paging,Segmentation,Swapping",
      "Race,Livelock,Starvation,Convoy"},1,10},
    {7,"In a producer-consumer problem, which semaphore tracks empty slots?",
     {"mutex","full","empty","binary"},2,10},
    {8,"A binary semaphore has values:",
     {"0 and 1","0 to N","1 to N","-1 and 0"},0,10},
    {9,"pthread_mutex_lock() blocks when:",
     {"Mutex is available","Another thread holds it","Thread is sleeping","Semaphore is 0"},1,10},
    {10,"What does sem_wait() do to a semaphore's value?",
     {"Increments it","Decrements it","Resets it","Doubles it"},1,10},
    {11,"Which GTK widget shows a scrollable list?",
     {"GtkLabel","GtkTreeView","GtkButton","GtkEntry"},1,10},
    {12,"POSIX stands for:",
     {"Portable OS Interface","Parallel OS Index",
      "Program OS Interconnect","Portable Open System IX"},0,10},
    {13,"Context switching is performed by:",
     {"The compiler","The OS scheduler","The hardware","The user"},1,10},
    {14,"A thread stack is:",
     {"Shared among all threads","Private to each thread","Stored in heap","Mapped to disk"},1,10},
    {15,"pthread_join() is used to:",
     {"Create a thread","Kill a thread","Wait for a thread to finish","Lock a mutex"},2,10},
    {16,"Round Robin scheduling uses:",
     {"Priority queues","Time quanta","FIFO order","Shortest job first"},1,10},
    {17,"Which signal terminates a process?",
     {"SIGINT","SIGUSR1","SIGCHLD","SIGALRM"},0,10},
    {18,"Virtual memory allows:",
     {"Faster CPUs","Programs larger than physical RAM","Multi-core processing","GPU access"},1,10},
    {19,"A spinlock is preferable when:",
     {"Wait time is long","Wait time is short","Memory is scarce","I/O is slow"},1,10},
    {20,"The critical section problem requires:",
     {"Only mutual exclusion","Mutual exclusion, progress, bounded waiting","Only bounded waiting","Only progress"},1,10},
};

void shared_init(SharedResources *s)
{
    memset(s, 0, sizeof(*s));

    pthread_mutex_init(&s->question_lock, NULL);
    pthread_mutex_init(&s->score_lock,    NULL);
    pthread_mutex_init(&s->queue_lock,    NULL);
    pthread_mutex_init(&s->control_lock,  NULL);

    /* queue_empty = SUBMISSION_QUEUE_SZ (all slots free)        */
    sem_init(&s->queue_empty, 0, SUBMISSION_QUEUE_SZ);
    /* queue_full  = 0 (no items yet)                            */
    sem_init(&s->queue_full,  0, 0);

    s->quiz_running = false;
    s->admin_pause  = false;
    s->on_update    = NULL;
    s->userdata     = NULL;
}

void shared_destroy(SharedResources *s)
{
    pthread_mutex_destroy(&s->question_lock);
    pthread_mutex_destroy(&s->score_lock);
    pthread_mutex_destroy(&s->queue_lock);
    pthread_mutex_destroy(&s->control_lock);
    sem_destroy(&s->queue_empty);
    sem_destroy(&s->queue_full);
}

void load_questions(SharedResources *s)
{
    pthread_mutex_lock(&s->question_lock);
    int n = (int)(sizeof(QUESTION_BANK) / sizeof(QUESTION_BANK[0]));
    if (n > MAX_QUESTIONS) n = MAX_QUESTIONS;
    memcpy(s->questions, QUESTION_BANK, n * sizeof(Question));
    s->question_count = n;
    pthread_mutex_unlock(&s->question_lock);
}

/* ── Random question assignment ─────────────────────────────── */
void assign_random_questions(SharedResources *s, int sid)
{
    pthread_mutex_lock(&s->question_lock);
    int pool[MAX_QUESTIONS];
    int n = s->question_count;
    for (int i = 0; i < n; i++) pool[i] = i;

    /* Fisher-Yates shuffle */
    for (int i = n - 1; i > 0; i--) {
        int j = rand() % (i + 1);
        int t = pool[i]; pool[i] = pool[j]; pool[j] = t;
    }
    int take = (QUESTIONS_PER_QUIZ < n) ? QUESTIONS_PER_QUIZ : n;
    for (int i = 0; i < take; i++)
        s->students[sid].assigned_questions[i] = pool[i];

    pthread_mutex_unlock(&s->question_lock);
}

/* ── Leaderboard sort (descending score) ────────────────────── */
int get_leaderboard(SharedResources *s, int out_ids[MAX_STUDENTS])
{
    pthread_mutex_lock(&s->score_lock);
    int n = s->student_count;
    int ids[MAX_STUDENTS];
    for (int i = 0; i < n; i++) ids[i] = i;

    /* Bubble sort (n is small) */
    for (int i = 0; i < n - 1; i++)
        for (int j = 0; j < n - i - 1; j++)
            if (s->students[ids[j]].score < s->students[ids[j+1]].score) {
                int t = ids[j]; ids[j] = ids[j+1]; ids[j+1] = t;
            }
    memcpy(out_ids, ids, n * sizeof(int));
    pthread_mutex_unlock(&s->score_lock);
    return n;
}
