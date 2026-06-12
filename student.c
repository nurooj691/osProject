#include "../include/quiz.h"

/*
 * student_thread()
 *
 * Each student:
 *   1. Waits for quiz to start
 *   2. Gets assigned questions (thread-safe)
 *   3. "Answers" each question (simulated think time)
 *   4. Enqueues submission (semaphore-controlled)
 *   5. Marks self FINISHED when done or time runs out
 */
void *student_thread(void *arg)
{
    StudentArg *sa = (StudentArg *)arg;
    SharedResources *s = sa->shared;
    int sid = sa->student_id;

    /* ── Wait for quiz to begin ─────────────────────────────── */
    while (true) {
        pthread_mutex_lock(&s->control_lock);
        bool running = s->quiz_running;
        pthread_mutex_unlock(&s->control_lock);
        if (running) break;
        usleep(100000);   /* poll every 100 ms                   */
    }

    pthread_mutex_lock(&s->score_lock);
    s->students[sid].state = ACTIVE;
    pthread_mutex_unlock(&s->score_lock);

    assign_random_questions(s, sid);

    /* ── Answer each assigned question ─────────────────────── */
    for (int qi = 0; qi < QUESTIONS_PER_QUIZ; qi++) {

        /* Respect admin pause */
        while (true) {
            pthread_mutex_lock(&s->control_lock);
            bool paused  = s->admin_pause;
            bool running = s->quiz_running;
            pthread_mutex_unlock(&s->control_lock);
            if (!running) goto done;
            if (!paused) break;
            usleep(200000);
        }

        /* Simulate student "thinking" (0.5 – 2.5 s) */
        int think_ms = 500 + rand() % 2000;
        usleep(think_ms * 1000);

        pthread_mutex_lock(&s->control_lock);
        bool still_running = s->quiz_running;
        pthread_mutex_unlock(&s->control_lock);
        if (!still_running) break;

        /* Choose a random answer (simulate 70 % correct rate)  */
        pthread_mutex_lock(&s->question_lock);
        int qidx    = s->students[sid].assigned_questions[qi];
        int correct = s->questions[qidx].correct;
        pthread_mutex_unlock(&s->question_lock);

        int chosen;
        if (rand() % 10 < 7)
            chosen = correct;                 /* correct answer  */
        else {
            do { chosen = rand() % MAX_OPTIONS; } while (chosen == correct);
        }

        Submission sub = {
            .student_id    = sid,
            .question_id   = qidx,
            .chosen_option = chosen,
            .submitted_at  = time(NULL),
        };
        enqueue_submission(s, &sub);
    }

done:
    pthread_mutex_lock(&s->score_lock);
    s->students[sid].state = FINISHED;
    pthread_mutex_unlock(&s->score_lock);

    /* Notify GUI */
    if (s->on_update) s->on_update(s->userdata);

    return NULL;
}

/* ── Submission queue operations ────────────────────────────── */

/*
 * enqueue_submission()
 * Blocks on queue_empty semaphore if queue is full (back-pressure).
 * Mutex protects the ring-buffer pointers.
 */
void enqueue_submission(SharedResources *s, Submission *sub)
{
    sem_wait(&s->queue_empty);              /* wait for a free slot */

    pthread_mutex_lock(&s->queue_lock);
    s->queue[s->q_tail] = *sub;
    s->q_tail = (s->q_tail + 1) % SUBMISSION_QUEUE_SZ;
    s->q_count++;
    pthread_mutex_unlock(&s->queue_lock);

    sem_post(&s->queue_full);              /* signal item available */
}

/*
 * dequeue_submission()
 * Blocks on queue_full semaphore if queue is empty.
 * Returns true on success, false if quiz ended with empty queue.
 */
bool dequeue_submission(SharedResources *s, Submission *out)
{
    /* Non-blocking peek: if quiz stopped and queue empty → done */
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 1;   /* 1-second timeout                        */

    int rc = sem_timedwait(&s->queue_full, &ts);
    if (rc != 0) return false;    /* timeout → check caller loop */

    pthread_mutex_lock(&s->queue_lock);
    *out = s->queue[s->q_head];
    s->q_head = (s->q_head + 1) % SUBMISSION_QUEUE_SZ;
    s->q_count--;
    pthread_mutex_unlock(&s->queue_lock);

    sem_post(&s->queue_empty);    /* release slot                 */
    return true;
}
