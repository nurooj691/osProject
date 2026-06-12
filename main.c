#include "../include/quiz.h"
#include <gtk/gtk.h>

#define MAX_HUMAN_STUDENTS 3

/* ─── Per-Student Window ────────────────────────────────────── */
typedef struct {
    int              student_id;
    SharedResources *shared;
    GtkWidget       *window;
    GtkWidget       *lbl_name;
    GtkWidget       *lbl_question_num;
    GtkWidget       *lbl_question;
    GtkWidget       *lbl_timer;
    GtkWidget       *lbl_score;
    GtkWidget       *lbl_feedback;
    GtkWidget       *radio[MAX_OPTIONS];
    GtkWidget       *radio_none;   /* hidden, used to clear selection */
    GtkWidget       *btn_submit;
    GtkWidget       *progress_bar;
    int              current_q_index;
    int              current_qidx;
} StudentWindow;

/* ─── App State ─────────────────────────────────────────────── */
typedef struct {
    SharedResources *shared;
    /* Setup screen */
    GtkWidget    *setup_window;
    GtkWidget    *spin_students;
    GtkWidget    *name_entry[MAX_HUMAN_STUDENTS];
    GtkWidget    *name_row[MAX_HUMAN_STUDENTS];
    /* Quiz */
    StudentWindow sw[MAX_HUMAN_STUDENTS];
    int           num_students;
    pthread_t     processor_tid;
    AdminArg      admin_arg;
    /* Leaderboard popup */
    GtkWidget    *lb_window;
    bool          quiz_active;
    /* Sequential student control */
    int           current_student_idx;
    time_t        student_start_time;
} AppState;

static AppState *g_app = NULL;

/* ─── Forward decls ─────────────────────────────────────────── */
static gboolean load_next_question(gpointer data);
static gboolean tick_admin(gpointer data);
static void     start_next_student(AppState *app);
static void     show_leaderboard_popup(AppState *app);
static void     on_submit_clicked(GtkButton *b, gpointer data);
static void     on_num_students_changed(GtkSpinButton *spin, gpointer data);
static void     on_start_clicked(GtkButton *b, gpointer data);
static void     build_student_window(StudentWindow *sw, int sid, const char *name, int total);

/* ═══════════════════════════════════════════════════════════════
 *  CSS
 * ═══════════════════════════════════════════════════════════════ */
static void apply_css(void) {
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "window { background-color: #1e1e2e; }"
        "label  { color: #cdd6f4; }"
        /* setup */
        ".setup-title { font-size: 22px; font-weight: bold; color: #cba6f7; }"
        ".setup-sub   { font-size: 13px; color: #6c7086; }"
        ".setup-label { font-size: 14px; color: #89b4fa; font-weight: bold; }"
        ".name-label  { font-size: 13px; color: #a6adc8; }"
        "entry { background-color: #313244; color: #cdd6f4; border-radius: 6px;"
        "        border: 1px solid #45475a; padding: 6px 10px; font-size: 14px; }"
        "entry:focus { border-color: #cba6f7; }"
        "spinbutton { background-color: #313244; color: #cdd6f4;"
        "             border-radius: 6px; border: 1px solid #45475a; }"
        /* buttons */
        "button { background-color: #45475a; color: #cdd6f4; border-radius: 8px;"
        "         border: 1px solid #6c7086; padding: 6px 18px; font-size: 13px; }"
        "button:hover { background-color: #585b70; }"
        ".btn-start { background-color: #a6e3a1; color: #1e1e2e; font-weight: bold;"
        "             font-size: 15px; padding: 10px 36px; border-radius: 10px; border: none; }"
        ".btn-start:hover { background-color: #84d4a0; }"
        ".btn-submit { background-color: #89b4fa; color: #1e1e2e; font-weight: bold;"
        "              font-size: 14px; padding: 8px 28px; border-radius: 8px; border: none; }"
        ".btn-submit:hover    { background-color: #74c7ec; }"
        ".btn-submit:disabled { background-color: #313244; color: #6c7086; }"
        ".btn-close { background-color: #cba6f7; color: #1e1e2e; font-weight: bold;"
        "             font-size: 14px; padding: 10px 36px; border-radius: 10px; border: none; }"
        /* quiz window */
        ".quiz-name  { font-size: 17px; font-weight: bold; color: #cba6f7; }"
        ".quiz-qnum  { font-size: 12px; color: #6c7086; }"
        ".quiz-qtxt  { font-size: 15px; color: #cdd6f4; }"
        ".quiz-timer { font-size: 24px; font-weight: bold; color: #f38ba8; }"
        ".quiz-score { font-size: 14px; color: #a6e3a1; font-weight: bold; }"
        ".quiz-fb-ok   { font-size: 14px; color: #a6e3a1; font-weight: bold; }"
        ".quiz-fb-err  { font-size: 14px; color: #f38ba8; font-weight: bold; }"
        ".quiz-fb-warn { font-size: 14px; color: #f9e2af; font-weight: bold; }"
        "radiobutton { color: #cdd6f4; font-size: 14px; margin: 4px 0; }"
        "radiobutton:hover { color: #cba6f7; }"
        "progressbar trough   { background-color: #313244; min-height: 10px; border-radius: 5px; }"
        "progressbar progress { background-color: #89b4fa; border-radius: 5px; }"
        /* leaderboard */
        ".lb-title       { font-size: 26px; font-weight: bold; color: #f9e2af; }"
        ".lb-winner-name { font-size: 30px; font-weight: bold; color: #f9e2af; }"
        ".lb-winner-pts  { font-size: 18px; color: #a6e3a1; }"
        ".lb-card        { background-color: #2a2a3e; border-radius: 12px; padding: 10px; border: 1px solid #45475a; }"
        ".lb-card-gold   { background-color: #2e2a1a; border-radius: 12px; padding: 10px; border: 2px solid #f9e2af; }"
        ".lb-card-silver { background-color: #22222e; border-radius: 12px; padding: 10px; border: 2px solid #bac2de; }"
        ".lb-card-bronze { background-color: #2a2018; border-radius: 12px; padding: 10px; border: 2px solid #fab387; }"
        ".lb-rank   { font-size: 13px; color: #6c7086; }"
        ".lb-name   { font-size: 17px; font-weight: bold; color: #cdd6f4; }"
        ".lb-score  { font-size: 16px; font-weight: bold; color: #a6e3a1; }"
        ".lb-acc    { font-size: 12px; color: #89b4fa; }"
        ".rank-gold   { color: #f9e2af; }"
        ".rank-silver { color: #bac2de; }"
        ".rank-bronze { color: #fab387; }"
        , -1, NULL);
    gtk_style_context_add_provider_for_screen(
        gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(css),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

/* ═══════════════════════════════════════════════════════════════
 *  HELPERS
 * ═══════════════════════════════════════════════════════════════ */
static const char *state_str(StudentState st) {
    switch(st) {
        case WAITING:  return "Waiting";
        case ACTIVE:   return "Active";
        case FINISHED: return "Done";
    }
    return "";
}

static void set_fb_class(GtkWidget *lbl, const char *cls) {
    GtkStyleContext *c = gtk_widget_get_style_context(lbl);
    gtk_style_context_remove_class(c, "quiz-fb-ok");
    gtk_style_context_remove_class(c, "quiz-fb-err");
    gtk_style_context_remove_class(c, "quiz-fb-warn");
    if (cls) gtk_style_context_add_class(c, cls);
}

/* ═══════════════════════════════════════════════════════════════
 *  LEADERBOARD POPUP
 * ═══════════════════════════════════════════════════════════════ */
static void show_leaderboard_popup(AppState *app) {
    SharedResources *s = app->shared;

    int order[MAX_STUDENTS];
    int n = get_leaderboard(s, order);

    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Final Results");
    gtk_window_set_default_size(GTK_WINDOW(win), 800, 600);
    gtk_window_set_modal(GTK_WINDOW(win), TRUE);
    gtk_window_set_position(GTK_WINDOW(win), GTK_WIN_POS_CENTER);
    gtk_window_maximize(GTK_WINDOW(win));
    gtk_container_set_border_width(GTK_CONTAINER(win), 0);
    app->lb_window = win;

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(win), vbox);

    /* ── Trophy header ── */
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(header, 28);
    gtk_widget_set_margin_bottom(header, 20);
    gtk_box_pack_start(GTK_BOX(vbox), header, FALSE, FALSE, 0);

    GtkWidget *trophy = gtk_label_new("🏆");
    gtk_style_context_add_class(gtk_widget_get_style_context(trophy), "lb-title");
    gtk_box_pack_start(GTK_BOX(header), trophy, FALSE, FALSE, 0);

    GtkWidget *title = gtk_label_new("Quiz Finished!");
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "lb-title");
    gtk_box_pack_start(GTK_BOX(header), title, FALSE, FALSE, 0);

    /* Winner banner — check for tie at top */
    pthread_mutex_lock(&s->score_lock);
    if (n > 0) {
        int top_score = s->students[order[0]].score;
        /* Count how many share the top score */
        int tie_count = 0;
        for (int i = 0; i < n; i++) {
            if (s->students[order[i]].score == top_score) tie_count++;
        }

        if (tie_count > 1) {
            /* TIE — build names string */
            char tie_names[256] = "";
            for (int i = 0; i < tie_count; i++) {
                if (i > 0) strncat(tie_names, "  &  ", sizeof tie_names - strlen(tie_names) - 1);
                strncat(tie_names, s->students[order[i]].name,
                        sizeof tie_names - strlen(tie_names) - 1);
            }
            char wbuf[300];
            snprintf(wbuf, sizeof wbuf, "🤝  %s", tie_names);
            GtkWidget *wname = gtk_label_new(wbuf);
            gtk_style_context_add_class(gtk_widget_get_style_context(wname), "lb-winner-name");
            gtk_box_pack_start(GTK_BOX(header), wname, FALSE, FALSE, 0);

            char wpbuf[64];
            snprintf(wpbuf, sizeof wpbuf, "%d points — It's a TIE! 🎉", top_score);
            GtkWidget *wpts = gtk_label_new(wpbuf);
            gtk_style_context_add_class(gtk_widget_get_style_context(wpts), "lb-winner-pts");
            gtk_box_pack_start(GTK_BOX(header), wpts, FALSE, FALSE, 0);
        } else {
            int wid = order[0];
            char wbuf[128];
            snprintf(wbuf, sizeof wbuf, "🥇  %s", s->students[wid].name);
            GtkWidget *wname = gtk_label_new(wbuf);
            gtk_style_context_add_class(gtk_widget_get_style_context(wname), "lb-winner-name");
            gtk_box_pack_start(GTK_BOX(header), wname, FALSE, FALSE, 0);

            char wpbuf[64];
            snprintf(wpbuf, sizeof wpbuf, "%d points — Winner! 🎉", s->students[wid].score);
            GtkWidget *wpts = gtk_label_new(wpbuf);
            gtk_style_context_add_class(gtk_widget_get_style_context(wpts), "lb-winner-pts");
            gtk_box_pack_start(GTK_BOX(header), wpts, FALSE, FALSE, 0);
        }
    }
    pthread_mutex_unlock(&s->score_lock);

    gtk_box_pack_start(GTK_BOX(vbox),
        gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);

    /* ── Ranking cards — tie-aware rank display ── */
    GtkWidget *cards_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(cards_box, 24);
    gtk_widget_set_margin_end(cards_box, 24);
    gtk_widget_set_margin_top(cards_box, 18);
    gtk_widget_set_margin_bottom(cards_box, 18);
    gtk_box_pack_start(GTK_BOX(vbox), cards_box, TRUE, TRUE, 0);

    pthread_mutex_lock(&s->score_lock);
    int display_rank = 1;   /* actual rank shown (skips on tie) */
    for (int rank = 0; rank < n; rank++) {
        int sid = order[rank];

        /* Same score as previous? show same rank (tie) */
        if (rank > 0 && s->students[sid].score == s->students[order[rank-1]].score) {
            /* keep display_rank same — it's a tie */
        } else {
            display_rank = rank + 1;
        }

        bool is_tied = false;
        /* Check if anyone shares this score */
        for (int j = 0; j < n; j++) {
            if (j != rank && s->students[order[j]].score == s->students[sid].score)
                { is_tied = true; break; }
        }

        const char *medal = display_rank==1 ? (is_tied?"🤝":"🥇")
                          : display_rank==2 ? "🥈"
                          : display_rank==3 ? "🥉" : "  ";
        double acc = s->students[sid].total_answered > 0
            ? 100.0 * s->students[sid].correct_answers / s->students[sid].total_answered
            : 0.0;

        GtkWidget *card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
        gtk_widget_set_margin_bottom(card, 2);
        GtkStyleContext *cc = gtk_widget_get_style_context(card);
        if      (display_rank == 1) gtk_style_context_add_class(cc, "lb-card-gold");
        else if (display_rank == 2) gtk_style_context_add_class(cc, "lb-card-silver");
        else if (display_rank == 3) gtk_style_context_add_class(cc, "lb-card-bronze");
        else                        gtk_style_context_add_class(cc, "lb-card");

        /* Medal */
        GtkWidget *lm = gtk_label_new(medal);
        gtk_widget_set_margin_start(lm, 4);
        gtk_box_pack_start(GTK_BOX(card), lm, FALSE, FALSE, 0);

        /* Rank — show "TIE" if tied */
        char rb[16];
        if (is_tied) snprintf(rb, sizeof rb, "TIE");
        else         snprintf(rb, sizeof rb, "#%d", display_rank);
        GtkWidget *lr = gtk_label_new(rb);
        gtk_style_context_add_class(gtk_widget_get_style_context(lr), "lb-rank");
        gtk_box_pack_start(GTK_BOX(card), lr, FALSE, FALSE, 0);

        /* Name */
        GtkWidget *ln = gtk_label_new(s->students[sid].name);
        gtk_label_set_xalign(GTK_LABEL(ln), 0.0f);
        GtkStyleContext *nc = gtk_widget_get_style_context(ln);
        gtk_style_context_add_class(nc, "lb-name");
        if      (rank == 0) gtk_style_context_add_class(nc, "rank-gold");
        else if (rank == 1) gtk_style_context_add_class(nc, "rank-silver");
        else if (rank == 2) gtk_style_context_add_class(nc, "rank-bronze");
        gtk_box_pack_start(GTK_BOX(card), ln, TRUE, TRUE, 0);

        /* Accuracy */
        char ab[32]; snprintf(ab, sizeof ab, "%.0f%% acc", acc);
        GtkWidget *la = gtk_label_new(ab);
        gtk_style_context_add_class(gtk_widget_get_style_context(la), "lb-acc");
        gtk_box_pack_end(GTK_BOX(card), la, FALSE, FALSE, 0);

        /* Score */
        char sb[32]; snprintf(sb, sizeof sb, "%d pts", s->students[sid].score);
        GtkWidget *ls = gtk_label_new(sb);
        gtk_style_context_add_class(gtk_widget_get_style_context(ls), "lb-score");
        gtk_box_pack_end(GTK_BOX(card), ls, FALSE, FALSE, 8);

        gtk_box_pack_start(GTK_BOX(cards_box), card, FALSE, FALSE, 0);
    }
    pthread_mutex_unlock(&s->score_lock);

    gtk_box_pack_start(GTK_BOX(vbox),
        gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);

    /* Close button */
    GtkWidget *close_btn = gtk_button_new_with_label("Close");
    gtk_style_context_add_class(gtk_widget_get_style_context(close_btn), "btn-close");
    gtk_widget_set_halign(close_btn, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(close_btn, 16);
    gtk_widget_set_margin_bottom(close_btn, 20);
    g_signal_connect_swapped(close_btn, "clicked",
                             G_CALLBACK(gtk_main_quit), NULL);
    gtk_box_pack_start(GTK_BOX(vbox), close_btn, FALSE, FALSE, 0);

    gtk_widget_show_all(win);
}

/* ═══════════════════════════════════════════════════════════════
 *  START NEXT STUDENT  (called after current student finishes/times out)
 * ═══════════════════════════════════════════════════════════════ */
static void start_next_student(AppState *app) {
    SharedResources *s = app->shared;
    int idx = app->current_student_idx;

    /* Close current student window */
    StudentWindow *cur = &app->sw[idx];
    if (cur->window) {
        gtk_widget_hide(cur->window);
        gtk_widget_destroy(cur->window);
        cur->window = NULL;
    }

    /* Mark current student finished */
    pthread_mutex_lock(&s->score_lock);
    s->students[idx].state = FINISHED;
    pthread_mutex_unlock(&s->score_lock);

    idx++;
    app->current_student_idx = idx;

    if (idx >= app->num_students) {
        /* All students done — show leaderboard */
        g_timeout_add(400, (GSourceFunc)show_leaderboard_popup, app);
        return;
    }

    /* Open next student's window */
    pthread_mutex_lock(&s->score_lock);
    char name[64];
    strncpy(name, s->students[idx].name, 63);
    s->students[idx].state = ACTIVE;
    pthread_mutex_unlock(&s->score_lock);

    app->sw[idx].shared = s;
    build_student_window(&app->sw[idx], idx, name, app->num_students);
    load_next_question(&app->sw[idx]);

    /* Reset per-student timer */
    app->student_start_time = time(NULL);

    /* Restart tick */
    g_timeout_add(1000, tick_admin, app);
}

/* ═══════════════════════════════════════════════════════════════
 *  ADMIN TICK  — per-student 30-second timer
 * ═══════════════════════════════════════════════════════════════ */
static gboolean tick_admin(gpointer data) {
    AppState *app = (AppState *)data;
    SharedResources *s = app->shared;
    int idx = app->current_student_idx;
    StudentWindow *sw = &app->sw[idx];

    int elapsed = (int)(time(NULL) - app->student_start_time);
    int rem = QUIZ_DURATION_SEC - elapsed;

    /* Check if student finished all questions early */
    pthread_mutex_lock(&s->score_lock);
    bool done = (s->students[idx].state == FINISHED);
    pthread_mutex_unlock(&s->score_lock);

    if (done || rem <= 0) {
        /* Time up or finished — show message then move on */
        if (!done && sw->window) {
            gtk_widget_set_sensitive(sw->btn_submit, FALSE);
            for (int o = 0; o < MAX_OPTIONS; o++)
                gtk_widget_set_sensitive(sw->radio[o], FALSE);
            gtk_label_set_text(GTK_LABEL(sw->lbl_timer), "⏱ 00:00");
            gtk_label_set_text(GTK_LABEL(sw->lbl_feedback),
                               "⏰ Time's up! Moving to next student...");
            set_fb_class(sw->lbl_feedback, "quiz-fb-warn");
        }
        /* Wait 1.5 sec so student can read the message, then move on */
        g_timeout_add(1500, (GSourceFunc)start_next_student, app);
        return G_SOURCE_REMOVE;
    }

    /* Update timer label */
    if (sw->window) {
        char tbuf[24];
        snprintf(tbuf, sizeof tbuf, "⏱ %02d:%02d", rem/60, rem%60);
        gtk_label_set_text(GTK_LABEL(sw->lbl_timer), tbuf);
    }
    return G_SOURCE_CONTINUE;
}

/* ═══════════════════════════════════════════════════════════════
 *  QUIZ WINDOW — LOAD NEXT QUESTION
 * ═══════════════════════════════════════════════════════════════ */
static gboolean load_next_question(gpointer data) {
    StudentWindow *sw = (StudentWindow *)data;
    SharedResources *s = sw->shared;
    int sid = sw->student_id;

    /* Check quiz still running */
    pthread_mutex_lock(&s->control_lock);
    bool running = s->quiz_running;
    pthread_mutex_unlock(&s->control_lock);
    if (!running) return G_SOURCE_REMOVE;

    if (sw->current_q_index >= QUESTIONS_PER_QUIZ) {
        /* All questions done */
        gtk_widget_set_sensitive(sw->btn_submit, FALSE);
        for (int o = 0; o < MAX_OPTIONS; o++)
            gtk_widget_set_sensitive(sw->radio[o], FALSE);
        gtk_label_set_text(GTK_LABEL(sw->lbl_question),
                           "You have answered all questions.\nWaiting for others to finish...");
        gtk_label_set_text(GTK_LABEL(sw->lbl_feedback), "✅ All done!");
        set_fb_class(sw->lbl_feedback, "quiz-fb-ok");
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(sw->progress_bar), 1.0);
        gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sw->progress_bar), "Complete!");
        pthread_mutex_lock(&s->score_lock);
        s->students[sid].state = FINISHED;
        pthread_mutex_unlock(&s->score_lock);
        return G_SOURCE_REMOVE;
    }

    pthread_mutex_lock(&s->question_lock);
    int qidx = s->students[sid].assigned_questions[sw->current_q_index];
    Question *q = &s->questions[qidx];

    char qnbuf[48];
    snprintf(qnbuf, sizeof qnbuf, "Question %d of %d",
             sw->current_q_index + 1, QUESTIONS_PER_QUIZ);
    gtk_label_set_text(GTK_LABEL(sw->lbl_question_num), qnbuf);
    gtk_label_set_text(GTK_LABEL(sw->lbl_question), q->text);

    for (int o = 0; o < MAX_OPTIONS; o++) {
        gtk_button_set_label(GTK_BUTTON(sw->radio[o]), q->options[o]);
        gtk_widget_set_sensitive(sw->radio[o], TRUE);
    }
    /* Activate hidden "none" radio to deselect all visible options */
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sw->radio_none), TRUE);
    pthread_mutex_unlock(&s->question_lock);

    sw->current_qidx = qidx;
    gtk_label_set_text(GTK_LABEL(sw->lbl_feedback), "");
    gtk_widget_set_sensitive(sw->btn_submit, TRUE);

    double frac = (double)sw->current_q_index / QUESTIONS_PER_QUIZ;
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(sw->progress_bar), frac);
    char pbuf[48];
    snprintf(pbuf, sizeof pbuf, "%d / %d answered",
             sw->current_q_index, QUESTIONS_PER_QUIZ);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sw->progress_bar), pbuf);

    return G_SOURCE_REMOVE;
}

/* ═══════════════════════════════════════════════════════════════
 *  SUBMIT ANSWER
 * ═══════════════════════════════════════════════════════════════ */
static void on_submit_clicked(GtkButton *b, gpointer data) {
    (void)b;
    StudentWindow *sw = (StudentWindow *)data;
    SharedResources *s = sw->shared;

    pthread_mutex_lock(&s->control_lock);
    bool running = s->quiz_running;
    pthread_mutex_unlock(&s->control_lock);

    if (!running) {
        gtk_label_set_text(GTK_LABEL(sw->lbl_feedback), "⏰ Quiz has ended!");
        set_fb_class(sw->lbl_feedback, "quiz-fb-warn");
        return;
    }

    /* Find selected option */
    int chosen = -1;
    for (int o = 0; o < MAX_OPTIONS; o++) {
        if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(sw->radio[o]))) {
            chosen = o; break;
        }
    }
    if (chosen == -1) {
        gtk_label_set_text(GTK_LABEL(sw->lbl_feedback),
                           "⚠️  Please select an answer!");
        set_fb_class(sw->lbl_feedback, "quiz-fb-warn");
        return;
    }

    /* Disable while processing */
    gtk_widget_set_sensitive(sw->btn_submit, FALSE);
    for (int o = 0; o < MAX_OPTIONS; o++)
        gtk_widget_set_sensitive(sw->radio[o], FALSE);

    /* Enqueue submission — semaphore controlled producer */
    Submission sub = {
        .student_id    = sw->student_id,
        .question_id   = sw->current_qidx,
        .chosen_option = chosen,
        .submitted_at  = time(NULL),
    };
    enqueue_submission(s, &sub);

    /* Immediate feedback */
    pthread_mutex_lock(&s->question_lock);
    int correct = s->questions[sw->current_qidx].correct;
    char correct_ans[MAX_STR];
    strncpy(correct_ans, s->questions[sw->current_qidx].options[correct], MAX_STR-1);
    pthread_mutex_unlock(&s->question_lock);

    if (chosen == correct) {
        gtk_label_set_text(GTK_LABEL(sw->lbl_feedback), "✅ Correct!  +10 points");
        set_fb_class(sw->lbl_feedback, "quiz-fb-ok");
    } else {
        char fb[MAX_STR + 32];
        snprintf(fb, sizeof fb, "❌ Wrong!  Correct: %s", correct_ans);
        gtk_label_set_text(GTK_LABEL(sw->lbl_feedback), fb);
        set_fb_class(sw->lbl_feedback, "quiz-fb-err");
    }

    /* Update score label (optimistic) */
    pthread_mutex_lock(&s->score_lock);
    int sc = s->students[sw->student_id].score + (chosen==correct ? 10 : 0);
    pthread_mutex_unlock(&s->score_lock);
    char sbuf[32];
    snprintf(sbuf, sizeof sbuf, "Score: %d", sc);
    gtk_label_set_text(GTK_LABEL(sw->lbl_score), sbuf);

    sw->current_q_index++;
    g_timeout_add(1500, load_next_question, sw);
}

/* ═══════════════════════════════════════════════════════════════
 *  BUILD STUDENT QUIZ WINDOW
 * ═══════════════════════════════════════════════════════════════ */
static void build_student_window(StudentWindow *sw, int sid,
                                 const char *name, int total) {
    (void)total;
    sw->student_id      = sid;
    sw->current_q_index = 0;

    sw->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    char wtitle[64];
    snprintf(wtitle, sizeof wtitle, "Quiz  —  %s", name);
    gtk_window_set_title(GTK_WINDOW(sw->window), wtitle);
    gtk_window_set_default_size(GTK_WINDOW(sw->window), 800, 600);
    gtk_window_set_position(GTK_WINDOW(sw->window), GTK_WIN_POS_CENTER);
    gtk_window_maximize(GTK_WINDOW(sw->window));
    g_signal_connect(sw->window, "delete-event", G_CALLBACK(gtk_true), NULL);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(sw->window), vbox);

    /* ── Header ── */
    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_start(hdr, 18);
    gtk_widget_set_margin_end(hdr, 18);
    gtk_widget_set_margin_top(hdr, 14);
    gtk_widget_set_margin_bottom(hdr, 10);
    gtk_box_pack_start(GTK_BOX(vbox), hdr, FALSE, FALSE, 0);

    sw->lbl_name = gtk_label_new(name);
    gtk_style_context_add_class(gtk_widget_get_style_context(sw->lbl_name), "quiz-name");
    gtk_box_pack_start(GTK_BOX(hdr), sw->lbl_name, TRUE, TRUE, 0);

    sw->lbl_score = gtk_label_new("Score: 0");
    gtk_style_context_add_class(gtk_widget_get_style_context(sw->lbl_score), "quiz-score");
    gtk_box_pack_end(GTK_BOX(hdr), sw->lbl_score, FALSE, FALSE, 8);

    sw->lbl_timer = gtk_label_new("⏱ 00:20");
    gtk_style_context_add_class(gtk_widget_get_style_context(sw->lbl_timer), "quiz-timer");
    gtk_box_pack_end(GTK_BOX(hdr), sw->lbl_timer, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(vbox),
        gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);

    /* ── Content ── */
    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(content, 22);
    gtk_widget_set_margin_end(content, 22);
    gtk_widget_set_margin_top(content, 16);
    gtk_widget_set_margin_bottom(content, 16);
    gtk_box_pack_start(GTK_BOX(vbox), content, TRUE, TRUE, 0);

    sw->lbl_question_num = gtk_label_new("Question 1 of 5");
    gtk_label_set_xalign(GTK_LABEL(sw->lbl_question_num), 0.0f);
    gtk_style_context_add_class(
        gtk_widget_get_style_context(sw->lbl_question_num), "quiz-qnum");
    gtk_box_pack_start(GTK_BOX(content), sw->lbl_question_num, FALSE, FALSE, 0);

    sw->lbl_question = gtk_label_new("Loading...");
    gtk_label_set_xalign(GTK_LABEL(sw->lbl_question), 0.0f);
    gtk_label_set_line_wrap(GTK_LABEL(sw->lbl_question), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(sw->lbl_question), 54);
    gtk_style_context_add_class(
        gtk_widget_get_style_context(sw->lbl_question), "quiz-qtxt");
    gtk_box_pack_start(GTK_BOX(content), sw->lbl_question, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(content),
        gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 2);

    /* Radio buttons */
    GtkWidget *rbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_box_pack_start(GTK_BOX(content), rbox, FALSE, FALSE, 0);

    /* Hidden "none selected" radio — first in group so it can clear others */
    sw->radio_none = gtk_radio_button_new_with_label(NULL, "");
    gtk_widget_set_no_show_all(sw->radio_none, TRUE);
    gtk_widget_hide(sw->radio_none);
    gtk_box_pack_start(GTK_BOX(rbox), sw->radio_none, FALSE, FALSE, 0);

    GSList *group = gtk_radio_button_get_group(GTK_RADIO_BUTTON(sw->radio_none));
    for (int o = 0; o < MAX_OPTIONS; o++) {
        sw->radio[o] = gtk_radio_button_new_with_label(group, "...");
        group = gtk_radio_button_get_group(GTK_RADIO_BUTTON(sw->radio[o]));
        gtk_widget_set_sensitive(sw->radio[o], FALSE);
        gtk_box_pack_start(GTK_BOX(rbox), sw->radio[o], FALSE, FALSE, 0);
    }
    /* Start with none selected */
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sw->radio_none), TRUE);

    sw->lbl_feedback = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(sw->lbl_feedback), 0.0f);
    gtk_label_set_line_wrap(GTK_LABEL(sw->lbl_feedback), TRUE);
    gtk_box_pack_start(GTK_BOX(content), sw->lbl_feedback, FALSE, FALSE, 2);

    sw->progress_bar = gtk_progress_bar_new();
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(sw->progress_bar), TRUE);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(sw->progress_bar), 0.0);
    gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sw->progress_bar), "0 / 5 answered");
    gtk_box_pack_start(GTK_BOX(content), sw->progress_bar, FALSE, FALSE, 4);

    sw->btn_submit = gtk_button_new_with_label("Submit Answer  →");
    gtk_style_context_add_class(
        gtk_widget_get_style_context(sw->btn_submit), "btn-submit");
    gtk_widget_set_sensitive(sw->btn_submit, FALSE);
    gtk_widget_set_halign(sw->btn_submit, GTK_ALIGN_END);
    g_signal_connect(sw->btn_submit, "clicked",
                     G_CALLBACK(on_submit_clicked), sw);
    gtk_box_pack_end(GTK_BOX(content), sw->btn_submit, FALSE, FALSE, 0);

    gtk_widget_show_all(sw->window);
}

/* ═══════════════════════════════════════════════════════════════
 *  SETUP SCREEN — START BUTTON
 * ═══════════════════════════════════════════════════════════════ */
static void on_start_clicked(GtkButton *b, gpointer data) {
    (void)b;
    AppState *app = (AppState *)data;
    SharedResources *s = app->shared;

    int n = (int)gtk_spin_button_get_value(
                GTK_SPIN_BUTTON(app->spin_students));
    app->num_students = n;

    /* Read student names from entries */
    char names[MAX_HUMAN_STUDENTS][64];
    for (int i = 0; i < n; i++) {
        const char *txt = gtk_entry_get_text(GTK_ENTRY(app->name_entry[i]));
        if (txt && strlen(txt) > 0)
            strncpy(names[i], txt, 63);
        else
            snprintf(names[i], 64, "Student %d", i+1);
    }

    /* Validate — at least one char per name */
    for (int i = 0; i < n; i++) {
        if (strlen(names[i]) == 0)
            snprintf(names[i], 64, "Student %d", i+1);
    }

    /* Hide setup window */
    gtk_widget_hide(app->setup_window);

    /* Init shared resources — all students registered but only first is ACTIVE */
    start_quiz(s, n);

    pthread_mutex_lock(&s->score_lock);
    for (int i = 0; i < n; i++) {
        strncpy(s->students[i].name, names[i], 63);
        s->students[i].state = WAITING;   /* all waiting initially */
    }
    s->students[0].state = ACTIVE;        /* first student goes first */
    pthread_mutex_unlock(&s->score_lock);

    /* Assign random questions for ALL students upfront */
    for (int i = 0; i < n; i++)
        assign_random_questions(s, i);

    /* Launch submission processor thread */
    app->admin_arg.shared = s;
    pthread_create(&app->processor_tid, NULL,
                   submission_processor_thread, &app->admin_arg);

    /* Sequential: open ONLY first student window */
    app->current_student_idx = 0;
    app->student_start_time  = time(NULL);

    app->sw[0].shared = s;
    build_student_window(&app->sw[0], 0, names[0], n);
    load_next_question(&app->sw[0]);

    /* Start per-student tick */
    g_timeout_add(1000, tick_admin, app);

    app->quiz_active = true;
}

/* ═══════════════════════════════════════════════════════════════
 *  SETUP SCREEN — SPINNER CHANGED
 * ═══════════════════════════════════════════════════════════════ */
static void on_num_students_changed(GtkSpinButton *spin, gpointer data) {
    AppState *app = (AppState *)data;
    int n = (int)gtk_spin_button_get_value(spin);
    for (int i = 0; i < MAX_HUMAN_STUDENTS; i++) {
        if (i < n)
            gtk_widget_show(app->name_row[i]);
        else
            gtk_widget_hide(app->name_row[i]);
    }
}

/* ═══════════════════════════════════════════════════════════════
 *  BUILD SETUP SCREEN
 * ═══════════════════════════════════════════════════════════════ */
static void build_setup_screen(AppState *app) {
    app->setup_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(app->setup_window), "Quiz Setup");
    gtk_window_set_default_size(GTK_WINDOW(app->setup_window), 600, 500);
    gtk_window_set_position(GTK_WINDOW(app->setup_window), GTK_WIN_POS_CENTER);
    gtk_window_maximize(GTK_WINDOW(app->setup_window));
    gtk_container_set_border_width(GTK_CONTAINER(app->setup_window), 0);
    g_signal_connect(app->setup_window, "destroy",
                     G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(app->setup_window), vbox);

    /* ── Top banner ── */
    GtkWidget *banner = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(banner, 30);
    gtk_widget_set_margin_bottom(banner, 20);
    gtk_box_pack_start(GTK_BOX(vbox), banner, FALSE, FALSE, 0);

    GtkWidget *icon = gtk_label_new("🎓");
    PangoAttrList *al = pango_attr_list_new();
    pango_attr_list_insert(al, pango_attr_scale_new(2.5));
    gtk_label_set_attributes(GTK_LABEL(icon), al);
    pango_attr_list_unref(al);
    gtk_box_pack_start(GTK_BOX(banner), icon, FALSE, FALSE, 0);

    GtkWidget *title = gtk_label_new("Online Quiz System");
    gtk_style_context_add_class(gtk_widget_get_style_context(title), "setup-title");
    gtk_box_pack_start(GTK_BOX(banner), title, FALSE, FALSE, 0);

    GtkWidget *sub = gtk_label_new("Operating Systems Project  ·  Section 4E");
    gtk_style_context_add_class(gtk_widget_get_style_context(sub), "setup-sub");
    gtk_box_pack_start(GTK_BOX(banner), sub, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(vbox),
        gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);

    /* ── Form area ── */
    GtkWidget *form = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_start(form, 40);
    gtk_widget_set_margin_end(form, 40);
    gtk_widget_set_margin_top(form, 20);
    gtk_widget_set_margin_bottom(form, 20);
    gtk_box_pack_start(GTK_BOX(vbox), form, TRUE, TRUE, 0);

    /* Number of students */
    GtkWidget *num_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_pack_start(GTK_BOX(form), num_row, FALSE, FALSE, 0);

    GtkWidget *num_lbl = gtk_label_new("Number of Students:");
    gtk_style_context_add_class(gtk_widget_get_style_context(num_lbl), "setup-label");
    gtk_label_set_xalign(GTK_LABEL(num_lbl), 0.0f);
    gtk_box_pack_start(GTK_BOX(num_row), num_lbl, TRUE, TRUE, 0);

    app->spin_students = gtk_spin_button_new_with_range(1, MAX_HUMAN_STUDENTS, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(app->spin_students), 2);
    gtk_widget_set_size_request(app->spin_students, 80, -1);
    g_signal_connect(app->spin_students, "value-changed",
                     G_CALLBACK(on_num_students_changed), app);
    gtk_box_pack_end(GTK_BOX(num_row), app->spin_students, FALSE, FALSE, 0);

    /* Name entry rows */
    const char *placeholders[] = {"Enter name for Student 1",
                                   "Enter name for Student 2",
                                   "Enter name for Student 3"};
    for (int i = 0; i < MAX_HUMAN_STUDENTS; i++) {
        GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        app->name_row[i] = row;

        char lbuf[24];
        snprintf(lbuf, sizeof lbuf, "Student %d Name:", i+1);
        GtkWidget *lbl = gtk_label_new(lbuf);
        gtk_style_context_add_class(gtk_widget_get_style_context(lbl), "name-label");
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        gtk_widget_set_size_request(lbl, 130, -1);
        gtk_box_pack_start(GTK_BOX(row), lbl, FALSE, FALSE, 0);

        app->name_entry[i] = gtk_entry_new();
        gtk_entry_set_placeholder_text(GTK_ENTRY(app->name_entry[i]),
                                       placeholders[i]);
        gtk_entry_set_max_length(GTK_ENTRY(app->name_entry[i]), 30);
        gtk_box_pack_start(GTK_BOX(row), app->name_entry[i], TRUE, TRUE, 0);

        gtk_box_pack_start(GTK_BOX(form), row, FALSE, FALSE, 0);

        /* Show only rows <= default spinner value (2) */
        if (i >= 2) gtk_widget_hide(row);
    }

    gtk_box_pack_start(GTK_BOX(vbox),
        gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);

    /* Start button */
    GtkWidget *btn_start = gtk_button_new_with_label("▶   Start Quiz");
    gtk_style_context_add_class(gtk_widget_get_style_context(btn_start), "btn-start");
    gtk_widget_set_halign(btn_start, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(btn_start, 18);
    gtk_widget_set_margin_bottom(btn_start, 24);
    g_signal_connect(btn_start, "clicked", G_CALLBACK(on_start_clicked), app);
    gtk_box_pack_start(GTK_BOX(vbox), btn_start, FALSE, FALSE, 0);

    gtk_widget_show_all(app->setup_window);
    /* Hide row 3 by default (spinner starts at 2) */
    gtk_widget_hide(app->name_row[2]);
}

/* ═══════════════════════════════════════════════════════════════
 *  MAIN
 * ═══════════════════════════════════════════════════════════════ */
int main(int argc, char *argv[]) {
    srand((unsigned)time(NULL));
    gtk_init(&argc, &argv);

    static SharedResources shared;
    static AppState app;
    memset(&app, 0, sizeof app);

    shared_init(&shared);
    load_questions(&shared);
    app.shared = &shared;
    g_app = &app;

    apply_css();
    build_setup_screen(&app);
    gtk_main();

    shared_destroy(&shared);
    return 0;
}
