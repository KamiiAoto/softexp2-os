/* Theme 3: English Buzz Quiz
 * 4 tasks: two players, quiz display, countdown.
 * Sem 0/1: UART output, 2: game state, 3: screen update notification.
 */
#ifdef QUIZ_PC
#include "quiz_pc.h"
#else
#include <stdio.h>
#include "mtk_c.h"
extern int init_com_streams(void);
extern int inkey(int ch);
extern int write(int fd, char *buf, int nbytes);
/* Compiler barriers keep state accesses within the protected region. */
static void lock_state(void)
{
    P(2);
    __asm__ __volatile__("" ::: "memory");
}
static void unlock_state(void)
{
    __asm__ __volatile__("" ::: "memory");
    V(2);
}
#endif

#define STATE_SEM 2
#ifdef QUIZ_PC
#define lock_state() P(STATE_SEM)
#define unlock_state() V(STATE_SEM)
#endif
#define UPDATE_SEM 3
#define BUZZ_LIMIT 15
#define ANSWER_LIMIT 10
#define RESULT_LIMIT 3
#ifndef WAIT_LOOPS
#define WAIT_LOOPS 20000UL
#endif

enum { PREPARE, BUZZ, ANSWER, RESULT, FINISHED };
enum { NONE, CORRECT, WRONG, TIMEOUT, NO_BUZZ };

typedef struct {
    const char *meaning;
    const char *choice[4];
    int correct;                /* 0-3 */
} Question;

/* Original questions. No copied TOEIC questions. */
static const Question questions[] = {
    {"To arrange for an event to take place at a different time.",
     {"approve", "reschedule", "notify", "complete"}, 1},
    {"Money paid back to someone for an expense they have already paid.",
     {"deposit", "salary", "reimbursement", "discount"}, 2},
    {"Meeting the conditions needed to receive something or take part.",
     {"eligible", "accurate", "temporary", "available"}, 0},
    {"A list or supply of goods that a business has in stock.",
     {"receipt", "itinerary", "invoice", "inventory"}, 3},
    {"A plan listing the places and times for a journey.",
     {"itinerary", "agenda", "contract", "directory"}, 0},
    {"To inform someone officially about something.",
     {"negotiate", "maintain", "notify", "inspect"}, 2},
    {"The work of repairing and improving an existing building.",
     {"recruitment", "renovation", "distribution", "installation"}, 1},
    {"An approximate calculation of how much something will cost.",
     {"receipt", "refund", "deposit", "estimate"}, 3},
    {"To act in accordance with a rule or requirement.",
     {"comply", "compete", "contribute", "consult"}, 0},
    {"Provided free of charge as a courtesy.",
     {"mandatory", "delayed", "complimentary", "portable"}, 2}
};

#define NQUESTIONS ((int)(sizeof(questions) / sizeof(questions[0])))

typedef struct {
    int question;
    int phase;
    int owner;                  /* 0 or 1; -1 = no answer right */
    int second;
    int remaining;
    int score[2];
    int message;
    int dirty;                  /* one outstanding screen notification */
} Game;

static Game game;

/* These operations are called while STATE_SEM is held. */
static void changed(void)
{
    if (!game.dirty) {
        game.dirty = 1;
        V(UPDATE_SEM);
    }
}

static void prepare_question(void)
{
    game.phase = PREPARE;
    game.owner = -1;
    game.second = 0;
    game.remaining = 0;
    game.message = NONE;
}

static void new_game(void)
{
    game.question = 0;
    game.score[0] = game.score[1] = 0;
    prepare_question();
}

static void finish_question(int message)
{
    game.phase = RESULT;
    game.remaining = RESULT_LIMIT;
    game.message = message;
    game.owner = -1;
}

/* Give the other player one chance; no player may answer twice. */
static void fail_answer(int message)
{
    if (!game.second) {
        game.owner = 1 - game.owner;
        game.second = 1;
        game.remaining = ANSWER_LIMIT;
        game.message = message;
    } else {
        finish_question(message);
    }
}

static void handle_key(int player, int key)
{
    lock_state();

    if (game.phase == FINISHED && (key == 'r' || key == 'R')) {
        new_game();
        changed();
    } else if (game.phase == BUZZ && (key == 'b' || key == 'B')) {
        /* The phase/owner update is atomic: only one player wins. */
        game.owner = player;
        game.phase = ANSWER;
        game.remaining = ANSWER_LIMIT;
        changed();
    } else if (game.phase == ANSWER && game.owner == player
               && key >= '1' && key <= '4') {
        if (key - '1' == questions[game.question].correct) {
            game.score[player]++;
            finish_question(CORRECT);
        } else {
            fail_answer(WRONG);
        }
        changed();
    }

    unlock_state();
}

static void player_loop(int player)
{
    int key;
    for (;;) {
        key = inkey(player);
        if (key >= 0)
            handle_key(player, key);
        skipmt();
    }
}

void player1_task(void)
{
    player_loop(0);
}

void player2_task(void)
{
    player_loop(1);
}

/* Game time is independent of input. Each tick is an approximate unit
 * on the experiment board (no RTC). Adjust WAIT_LOOPS after testing. */
static void timer_tick(void)
{
    lock_state();

    if (game.phase == BUZZ || game.phase == ANSWER || game.phase == RESULT) {
        game.remaining--;
        if (game.remaining == 0) {
            if (game.phase == BUZZ) {
                finish_question(NO_BUZZ);
            } else if (game.phase == ANSWER) {
                fail_answer(TIMEOUT);
            } else if (++game.question == NQUESTIONS) {
                game.phase = FINISHED;
            } else {
                prepare_question();
            }
        }
        changed();
    }

    unlock_state();
}

void timer_task(void)
{
#ifndef QUIZ_PC
    int i;
    volatile unsigned long j;
#endif
    for (;;) {
#ifdef QUIZ_PC
        host_sleep(host_tick_ms);
#else
        for (i = 0; i < 12; i++) {
            for (j = 0; j < WAIT_LOOPS; j++) { }
            skipmt();
        }
#endif
        timer_tick();
    }
}

static const char *message_text(int message)
{
    switch (message) {
    case CORRECT: return "Correct!";
    case WRONG: return "Incorrect!";
    case TIMEOUT: return "Time up!";
    case NO_BUZZ: return "No buzz.";
    default: return "";
    }
}

/* All strings and score ranges are bounded by the question table.
 * Only the quiz task owns the local formatting and output buffer. */
static void format_screen(char *buf, const Game *g)
{
    const Question *q;
    int n;
    n = sprintf(buf, "\033[H\033[2J=== ENGLISH QUIZ BATTLE ===\n"
                "P1: %d     P2: %d\n\n", g->score[0], g->score[1]);
    if (g->phase == FINISHED) {
        sprintf(buf + n, "%s\nPress r to restart.\n",
                g->score[0] == g->score[1] ? "DRAW!" :
                g->score[0] > g->score[1] ? "P1 WINS!" : "P2 WINS!");
        return;
    }
    q = &questions[g->question];
    n += sprintf(buf + n, "Question %d/%d\n%s\n\n"
                 "1. %s\n2. %s\n3. %s\n4. %s\n\n",
                 g->question + 1, NQUESTIONS, q->meaning,
                 q->choice[0], q->choice[1], q->choice[2], q->choice[3]);
    if (g->phase == PREPARE) {
        sprintf(buf + n, "Get ready...\n");
    } else if (g->phase == BUZZ) {
        sprintf(buf + n, "Press B to buzz!\nTime: %d ticks\n", g->remaining);
    } else if (g->phase == ANSWER) {
        sprintf(buf + n, "%s\nP%d: answer 1-4. Other player: wait.\n"
                "Time: %d ticks\n", message_text(g->message),
                g->owner + 1, g->remaining);
    } else {
        sprintf(buf + n, "%s\nAnswer: %s\nNext in %d ticks\n",
                message_text(g->message), q->choice[q->correct], g->remaining);
    }
}

static void send_screen(char *buf)
{
#ifdef QUIZ_PC
    host_output(buf);
#else
    int n = 0;
    while (buf[n]) n++;
    P(SEM_COM0_OUT);
    write(3, buf, n);
    V(SEM_COM0_OUT);
    P(SEM_COM1_OUT);
    write(4, buf, n);
    V(SEM_COM1_OUT);
#endif
}

/* Start accepting buzzes after the initial question has been displayed. */
static void open_question(void)
{
    lock_state();
    if (game.phase == PREPARE) {
        game.phase = BUZZ;
        game.remaining = BUZZ_LIMIT;
        changed();
    }
    unlock_state();
}

void quiz_task(void)
{
    Game snapshot;
    char buf[512];

    for (;;) {
        P(UPDATE_SEM);           /* sleep until a game event */
        lock_state();
        snapshot = game;
        game.dirty = 0;
        unlock_state();

        format_screen(buf, &snapshot);
        send_screen(buf);        /* do not hold STATE_SEM during UART output */
        if (snapshot.phase == PREPARE)
            open_question();
    }
}

#ifndef QUIZ_PC
void exit(int status)
{
    (void)status;
    for (;;) { }
}

int main(void)
{
    if (init_com_streams() != 0)
        exit(1);
    init_kernel();
    init_sem_count();
    semaphore[STATE_SEM].count = 1;
    semaphore[UPDATE_SEM].count = 1;
    new_game();
    game.dirty = 1;
    set_task(player1_task);
    set_task(player2_task);
    set_task(quiz_task);
    set_task(timer_task);
    begin_sch();
    for (;;) { }
    return 0;
}
#else
#include "quiz_pc_main.h"
#endif
