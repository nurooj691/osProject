/*
 * quiz_cli.c  —  CLI version of the Multi-Threaded Quiz System
 *
 * Build:  gcc -Wall -g quiz_cli.c -o quiz_cli -lpthread -lrt
 * Run:    ./quiz_cli [num_students]
 *
 * Demonstrates: pthreads, mutex, semaphores, producer-consumer
 * No GTK dependency — runs on any Ubuntu terminal.
 */

#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <stdbool.h>

/* ─── Configuration ─────────────────────────────────────────── */
#define MAX_STUDENTS        8
#define MAX_QUESTIONS       10
#define MAX_OPTIONS         4
#define MAX_STR            256
#define QUIZ_DURATION_SEC  15
#define SUBMISSION_QUEUE_SZ 6
#define QUESTIONS_PER_QUIZ  4

/* ─── Data Types ─────────────────────────────────────────────── */
typedef struct {
    int  id;
    char text[MAX_STR];
    char options[MAX_OPTIONS][MAX_STR];
    int  correct;
    int  points;
} Question;

typedef struct {
    int    student_id;
    int    question_id;
    int    chosen_option;
    time_t submitted_at;
} Submission;

typedef enum { WAITING, ACTIVE, FINISHED } StudentState;

typedef struct {
    int          id;
    char         name[64];
    int          score;
    int          total_answered;
    int          correct_answers;
    StudentState state;
    int          assigned_questions[QUESTIONS_PER_QUIZ];
} Student;

/* ─── Shared Resources ──────────────────────────────────────── */
typedef struct {
    Question        questions[MAX_QUESTIONS];
    int             question_count;
    pthread_mutex_t question_lock;

    Student         students[MAX_STUDENTS];
    int             student_count;
    pthread_mutex_t score_lock;

    Submission      queue[SUBMISSION_QUEUE_SZ];
    int             q_head, q_tail, q_count;
    sem_t           queue_empty;
    sem_t           queue_full;
    pthread_mutex_t queue_lock;

    bool            quiz_running;
    time_t          quiz_start;
    pthread_mutex_t control_lock;
} Shared;

/* ─── Questions ─────────────────────────────────────────────── */
static void load_questions(Shared *s) {
    static const Question QB[] = {
        {1,"Which scheduling algorithm gives shortest average wait?",
         {"FCFS","SJF","Round Robin","Priority"},1,10},
        {2,"A mutex ensures:",
         {"Memory safety","Mutual exclusion","Process isolation","I/O order"},1,10},
        {3,"Semaphores were introduced by:",
         {"Dijkstra","Knuth","Turing","Hoare"},0,10},
        {4,"Race condition occurs when:",
         {"Memory overflows","Threads share data concurrently without sync","A process starves","Deadlock forms"},1,10},
        {5,"POSIX thread create function:",
         {"fork()","pthread_create()","exec()","clone()"},1,10},
        {6,"Deadlock requires how many conditions?",
         {"2","3","4","5"},2,10},
        {7,"sem_wait() does what to semaphore value?",
         {"Increments","Decrements","Resets","Doubles"},1,10},
        {8,"Binary semaphore valid values:",
         {"0 and 1","0 to N","1 to N","-1 and 0"},0,10},
        {9,"pthread_join() is used to:",
         {"Create a thread","Kill a thread","Wait for thread to finish","Lock mutex"},2,10},
        {10,"Context switching is performed by:",
         {"Compiler","OS scheduler","Hardware","User"},1,10},
    };
    pthread_mutex_lock(&s->question_lock);
    int n = sizeof(QB)/sizeof(QB[0]);
    memcpy(s->questions, QB, n * sizeof(Question));
    s->question_count = n;
    pthread_mutex_unlock(&s->question_lock);
}

/* ─── Init / Destroy ────────────────────────────────────────── */
static void shared_init(Shared *s) {
    memset(s, 0, sizeof(*s));
    pthread_mutex_init(&s->question_lock, NULL);
    pthread_mutex_init(&s->score_lock,    NULL);
    pthread_mutex_init(&s->queue_lock,    NULL);
    pthread_mutex_init(&s->control_lock,  NULL);
    sem_init(&s->queue_empty, 0, SUBMISSION_QUEUE_SZ);
    sem_init(&s->queue_full,  0, 0);
    s->quiz_running = false;
}

static void shared_destroy(Shared *s) {
    pthread_mutex_destroy(&s->question_lock);
    pthread_mutex_destroy(&s->score_lock);
    pthread_mutex_destroy(&s->queue_lock);
    pthread_mutex_destroy(&s->control_lock);
    sem_destroy(&s->queue_empty);
    sem_destroy(&s->queue_full);
}

/* ─── Queue operations ──────────────────────────────────────── */
static void enqueue(Shared *s, Submission *sub) {
    sem_wait(&s->queue_empty);
    pthread_mutex_lock(&s->queue_lock);
    s->queue[s->q_tail] = *sub;
    s->q_tail = (s->q_tail + 1) % SUBMISSION_QUEUE_SZ;
    s->q_count++;
    pthread_mutex_unlock(&s->queue_lock);
    sem_post(&s->queue_full);
}

static bool dequeue(Shared *s, Submission *out) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 1;
    if (sem_timedwait(&s->queue_full, &ts) != 0) return false;
    pthread_mutex_lock(&s->queue_lock);
    *out = s->queue[s->q_head];
    s->q_head = (s->q_head + 1) % SUBMISSION_QUEUE_SZ;
    s->q_count--;
    pthread_mutex_unlock(&s->queue_lock);
    sem_post(&s->queue_empty);
    return true;
}

/* ─── Random question assignment ────────────────────────────── */
static void assign_questions(Shared *s, int sid) {
    pthread_mutex_lock(&s->question_lock);
    int pool[MAX_QUESTIONS];
    int n = s->question_count;
    for (int i = 0; i < n; i++) pool[i] = i;
    for (int i = n-1; i > 0; i--) {
        int j = rand() % (i+1);
        int t = pool[i]; pool[i] = pool[j]; pool[j] = t;
    }
    int take = QUESTIONS_PER_QUIZ < n ? QUESTIONS_PER_QUIZ : n;
    for (int i = 0; i < take; i++)
        s->students[sid].assigned_questions[i] = pool[i];
    pthread_mutex_unlock(&s->question_lock);
}

/* ─── Student thread ────────────────────────────────────────── */
typedef struct { int id; Shared *s; } SArg;

static void *student_thread(void *arg) {
    SArg *sa = (SArg *)arg;
    Shared *s = sa->s;
    int sid = sa->id;

    /* Wait for quiz start */
    while (true) {
        pthread_mutex_lock(&s->control_lock);
        bool r = s->quiz_running;
        pthread_mutex_unlock(&s->control_lock);
        if (r) break;
        usleep(100000);
    }

    pthread_mutex_lock(&s->score_lock);
    s->students[sid].state = ACTIVE;
    pthread_mutex_unlock(&s->score_lock);

    assign_questions(s, sid);
    printf("[Thread %d] %s started quiz\n", sid, s->students[sid].name);

    for (int qi = 0; qi < QUESTIONS_PER_QUIZ; qi++) {
        pthread_mutex_lock(&s->control_lock);
        bool running = s->quiz_running;
        pthread_mutex_unlock(&s->control_lock);
        if (!running) break;

        usleep((500 + rand() % 1500) * 1000);   /* think time */

        pthread_mutex_lock(&s->question_lock);
        int qidx    = s->students[sid].assigned_questions[qi];
        int correct = s->questions[qidx].correct;
        pthread_mutex_unlock(&s->question_lock);

        int chosen = (rand() % 10 < 7) ? correct : (rand() % MAX_OPTIONS);
        Submission sub = { sid, qidx, chosen, time(NULL) };
        enqueue(s, &sub);

        printf("[Thread %d] %s submitted answer for Q%d (%s)\n",
               sid, s->students[sid].name, qidx+1,
               chosen == correct ? "CORRECT" : "WRONG");
    }

    pthread_mutex_lock(&s->score_lock);
    s->students[sid].state = FINISHED;
    pthread_mutex_unlock(&s->score_lock);
    printf("[Thread %d] %s finished quiz\n", sid, s->students[sid].name);
    return NULL;
}

/* ─── Submission processor thread ───────────────────────────── */
static void *processor_thread(void *arg) {
    Shared *s = (Shared *)arg;
    while (true) {
        Submission sub;
        if (!dequeue(s, &sub)) {
            pthread_mutex_lock(&s->control_lock);
            bool r = s->quiz_running;
            pthread_mutex_unlock(&s->control_lock);
            pthread_mutex_lock(&s->queue_lock);
            int q = s->q_count;
            pthread_mutex_unlock(&s->queue_lock);
            if (!r && q == 0) break;
            continue;
        }
        pthread_mutex_lock(&s->question_lock);
        int correct = s->questions[sub.question_id].correct;
        int points  = s->questions[sub.question_id].points;
        pthread_mutex_unlock(&s->question_lock);

        bool ok = (sub.chosen_option == correct);
        pthread_mutex_lock(&s->score_lock);
        s->students[sub.student_id].total_answered++;
        if (ok) {
            s->students[sub.student_id].score += points;
            s->students[sub.student_id].correct_answers++;
        }
        pthread_mutex_unlock(&s->score_lock);
        printf("[Processor] Graded %s's Q%d → %s (+%d)\n",
               s->students[sub.student_id].name,
               sub.question_id+1,
               ok ? "CORRECT" : "WRONG",
               ok ? points : 0);
    }
    return NULL;
}

/* ─── Admin timer thread ────────────────────────────────────── */
static void *admin_thread(void *arg) {
    Shared *s = (Shared *)arg;
    while (true) {
        pthread_mutex_lock(&s->control_lock);
        bool r = s->quiz_running;
        time_t elapsed = time(NULL) - s->quiz_start;
        pthread_mutex_unlock(&s->control_lock);
        if (!r) break;
        int rem = QUIZ_DURATION_SEC - (int)elapsed;
        printf("[Admin]  Time remaining: %d s\n", rem > 0 ? rem : 0);
        if (rem <= 0) {
            pthread_mutex_lock(&s->control_lock);
            s->quiz_running = false;
            pthread_mutex_unlock(&s->control_lock);
            printf("[Admin]  Time's up! Quiz ended.\n");
            break;
        }
        sleep(5);
    }
    return NULL;
}

/* ─── Leaderboard print ─────────────────────────────────────── */
static void print_leaderboard(Shared *s) {
    int ids[MAX_STUDENTS];
    int n = s->student_count;
    for (int i = 0; i < n; i++) ids[i] = i;
    for (int i = 0; i < n-1; i++)
        for (int j = 0; j < n-i-1; j++)
            if (s->students[ids[j]].score < s->students[ids[j+1]].score) {
                int t = ids[j]; ids[j] = ids[j+1]; ids[j+1] = t;
            }

    printf("\n╔══════════════════════════════════════════════╗\n");
    printf("║          🏆  FINAL LEADERBOARD               ║\n");
    printf("╠══════════════════════════════════════════════╣\n");
    printf("║  Rank  Name              Score  Accuracy     ║\n");
    printf("╠══════════════════════════════════════════════╣\n");
    for (int r = 0; r < n; r++) {
        int sid = ids[r];
        double acc = s->students[sid].total_answered > 0
            ? 100.0 * s->students[sid].correct_answers
              / s->students[sid].total_answered : 0;
        printf("║  #%-3d  %-17s %3d    %5.1f%%          ║\n",
               r+1,
               s->students[sid].name,
               s->students[sid].score,
               acc);
    }
    printf("╚══════════════════════════════════════════════╝\n\n");
}

/* ─── Main ──────────────────────────────────────────────────── */
static const char *NAMES[] = {
    "Urooj","Rafia","Aqsa","Zara","Hira","Bilal","Hamza","Saad"
};

int main(int argc, char *argv[]) {
    srand((unsigned)time(NULL));

    int n = 5;
    if (argc > 1) n = atoi(argv[1]);
    if (n < 1) n = 1;
    if (n > MAX_STUDENTS) n = MAX_STUDENTS;

    static Shared shared;
    shared_init(&shared);
    load_questions(&shared);

    /* Setup students */
    shared.student_count = n;
    for (int i = 0; i < n; i++) {
        strncpy(shared.students[i].name, NAMES[i], 63);
        shared.students[i].id = i;
    }

    printf("\n=== Multi-Threaded Online Quiz System (CLI) ===\n");
    printf("Students: %d   Questions/student: %d   Duration: %ds\n",
           n, QUESTIONS_PER_QUIZ, QUIZ_DURATION_SEC);
    printf("Sync: %d student threads + admin thread + processor thread\n\n",n);

    /* Start quiz */
    pthread_mutex_lock(&shared.control_lock);
    shared.quiz_running = true;
    shared.quiz_start   = time(NULL);
    pthread_mutex_unlock(&shared.control_lock);

    /* Launch threads */
    pthread_t stids[MAX_STUDENTS];
    SArg      sargs[MAX_STUDENTS];
    for (int i = 0; i < n; i++) {
        sargs[i].id = i; sargs[i].s = &shared;
        pthread_create(&stids[i], NULL, student_thread, &sargs[i]);
    }

    pthread_t atid, ptid;
    pthread_create(&atid, NULL, admin_thread,   &shared);
    pthread_create(&ptid, NULL, processor_thread, &shared);

    /* Wait for all */
    for (int i = 0; i < n; i++) pthread_join(stids[i], NULL);
    pthread_join(atid, NULL);
    pthread_join(ptid, NULL);

    print_leaderboard(&shared);
    shared_destroy(&shared);
    return 0;
}
