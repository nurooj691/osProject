#include "../include/quiz.h"

/*
 * admin_thread()
 *
 * Responsibilities:
 *  - Monitor elapsed time → stop quiz when QUIZ_DURATION_SEC expires
 *  - Update each student's time_remaining every second
 *  - Notify GUI on every tick
 */
void *admin_thread(void *arg)
{
    AdminArg *aa = (AdminArg *)arg;
    SharedResources *s = aa->shared;

    while (true) {
        pthread_mutex_lock(&s->control_lock);
        bool running = s->quiz_running;
        pthread_mutex_unlock(&s->control_lock);
        if (!running) break;

        time_t elapsed = time(NULL) - s->quiz_start;
        int remaining  = (int)(QUIZ_DURATION_SEC - elapsed);

        /* Update per-student countdown (mutex-protected) */
        pthread_mutex_lock(&s->score_lock);
        for (int i = 0; i < s->student_count; i++) {
            if (s->students[i].state == ACTIVE)
                s->students[i].time_remaining = (remaining > 0) ? remaining : 0;
        }
        pthread_mutex_unlock(&s->score_lock);

        /* Notify GUI */
        if (s->on_update) s->on_update(s->userdata);

        if (remaining <= 0) {
            /* Time's up — stop quiz */
            pthread_mutex_lock(&s->control_lock);
            s->quiz_running = false;
            pthread_mutex_unlock(&s->control_lock);
            if (s->on_update) s->on_update(s->userdata);
            break;
        }

        sleep(1);
    }
    return NULL;
}

/*
 * submission_processor_thread()
 *
 * Continuously dequeues submissions and:
 *  - Validates answer against question bank (mutex-protected read)
 *  - Updates student score (mutex-protected write)
 *  - Triggers GUI refresh
 */
void *submission_processor_thread(void *arg)
{
    AdminArg *aa = (AdminArg *)arg;
    SharedResources *s = aa->shared;

    while (true) {
        Submission sub;
        bool got = dequeue_submission(s, &sub);

        if (!got) {
            /* Timed out — check if we should exit */
            pthread_mutex_lock(&s->control_lock);
            bool running = s->quiz_running;
            pthread_mutex_unlock(&s->control_lock);

            /* Also drain any remaining items even after quiz ends */
            pthread_mutex_lock(&s->queue_lock);
            int remaining_items = s->q_count;
            pthread_mutex_unlock(&s->queue_lock);

            if (!running && remaining_items == 0) break;
            continue;
        }

        /* ── Grade submission ──────────────────────────────── */
        pthread_mutex_lock(&s->question_lock);
        int correct = s->questions[sub.question_id].correct;
        int points  = s->questions[sub.question_id].points;
        pthread_mutex_unlock(&s->question_lock);

        bool is_correct = (sub.chosen_option == correct);

        /* ── Update scoreboard (mutex-protected) ───────────── */
        pthread_mutex_lock(&s->score_lock);
        int sid = sub.student_id;
        s->students[sid].total_answered++;
        if (is_correct) {
            s->students[sid].score          += points;
            s->students[sid].correct_answers++;
        }
        pthread_mutex_unlock(&s->score_lock);

        /* Notify GUI */
        if (s->on_update) s->on_update(s->userdata);
    }
    return NULL;
}

/* ── Quiz lifecycle ─────────────────────────────────────────── */

void start_quiz(SharedResources *s, int num_students)
{
    pthread_mutex_lock(&s->control_lock);
    s->quiz_running = true;
    s->quiz_start   = time(NULL);
    s->admin_pause  = false;
    pthread_mutex_unlock(&s->control_lock);

    pthread_mutex_lock(&s->score_lock);
    s->student_count = num_students;
    for (int i = 0; i < num_students; i++) {
        s->students[i].score          = 0;
        s->students[i].total_answered = 0;
        s->students[i].correct_answers= 0;
        s->students[i].state          = WAITING;
        s->students[i].time_remaining = QUIZ_DURATION_SEC;
    }
    pthread_mutex_unlock(&s->score_lock);
}

void stop_quiz(SharedResources *s)
{
    pthread_mutex_lock(&s->control_lock);
    s->quiz_running = false;
    pthread_mutex_unlock(&s->control_lock);
}
