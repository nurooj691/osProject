#ifndef QUIZ_H
#define QUIZ_H

#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <stdbool.h>

/* ─── Configuration ─────────────────────────────────────────── */
#define MAX_STUDENTS        10
#define MAX_QUESTIONS       20
#define MAX_OPTIONS          4
#define MAX_STR            256
#define QUIZ_DURATION_SEC   40  /* seconds per quiz session      */
#define SUBMISSION_QUEUE_SZ  8   /* semaphore-controlled capacity */
#define QUESTIONS_PER_QUIZ   5   /* questions drawn per student   */

/* ─── Question Bank ─────────────────────────────────────────── */
typedef struct {
    int    id;
    char   text[MAX_STR];
    char   options[MAX_OPTIONS][MAX_STR];
    int    correct;   /* 0-indexed                                */
    int    points;
} Question;

/* ─── Submission ─────────────────────────────────────────────── */
typedef struct {
    int student_id;
    int question_id;
    int chosen_option;   /* 0-indexed                            */
    time_t submitted_at;
} Submission;

/* ─── Student ────────────────────────────────────────────────── */
typedef enum { WAITING, ACTIVE, FINISHED } StudentState;

typedef struct {
    int          id;
    char         name[64];
    int          score;
    int          total_answered;
    int          correct_answers;
    StudentState state;
    int          assigned_questions[QUESTIONS_PER_QUIZ];
    int          time_remaining;   /* seconds                     */
} Student;

/* ─── Shared Resources ──────────────────────────────────────── */
typedef struct {
    /* Question bank */
    Question    questions[MAX_QUESTIONS];
    int         question_count;
    pthread_mutex_t question_lock;

    /* Scoreboard */
    Student     students[MAX_STUDENTS];
    int         student_count;
    pthread_mutex_t score_lock;

    /* Submission queue (ring buffer) */
    Submission  queue[SUBMISSION_QUEUE_SZ];
    int         q_head, q_tail, q_count;
    sem_t       queue_empty;   /* slots available to produce     */
    sem_t       queue_full;    /* items available to consume     */
    pthread_mutex_t queue_lock;

    /* Quiz control */
    bool        quiz_running;
    time_t      quiz_start;
    pthread_mutex_t control_lock;

    /* Admin action flag */
    bool        admin_pause;

    /* GUI callback (set by GTK layer) */
    void (*on_update)(void *userdata);
    void *userdata;
} SharedResources;

/* ─── Thread Arguments ──────────────────────────────────────── */
typedef struct {
    int               student_id;
    SharedResources  *shared;
} StudentArg;

typedef struct {
    SharedResources  *shared;
} AdminArg;

/* ─── Public API ─────────────────────────────────────────────── */
void  shared_init(SharedResources *s);
void  shared_destroy(SharedResources *s);
void  load_questions(SharedResources *s);

void *student_thread(void *arg);
void *admin_thread(void *arg);
void *submission_processor_thread(void *arg);

void  start_quiz(SharedResources *s, int num_students);
void  stop_quiz(SharedResources *s);
void  enqueue_submission(SharedResources *s, Submission *sub);
bool  dequeue_submission(SharedResources *s, Submission *out);

/* Utility */
void  assign_random_questions(SharedResources *s, int student_id);
int   get_leaderboard(SharedResources *s, int out_ids[MAX_STUDENTS]);

#endif /* QUIZ_H */
