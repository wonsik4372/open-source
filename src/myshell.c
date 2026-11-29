#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE 

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include "mycmd.h"

int getargs(char *cmd, char **argv);
void run(int narg, char **argv);
void wait_fg(pid_t *pids, int n);
void set_signal(int signo, void (*func)(int));
void set_child_signals(int bg);
void tstp_handler(int signo);

pid_t stopped[2];      /* Ctrl-Z 로 정지된 작업의 PID (파이프라인이면 최대 2개) */
int nstopped = 0;
volatile int got_tstp = 0;   /* Ctrl-Z(SIGTSTP) 를 받았는지 표시 */

int main()
{
    char buf[256];
    char *argv[50];
    char *argv2[50];
    int narg, i, j, n, bg, p[2];
    pid_t pid, pid2, pids[2];

    signal(SIGINT, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    set_signal(SIGTSTP, tstp_handler);

    while (1) {
        while (waitpid(-1, NULL, WNOHANG) > 0)
            ;

        printf("shell> ");
        fflush(stdout);

        if (fgets(buf, 256, stdin) == NULL) {
            if (feof(stdin))
                break;
            clearerr(stdin);
            printf("\n");
            continue;
        }

        buf[strlen(buf) - 1] = '\0';

        narg = getargs(buf, argv);
        if (narg == 0)
            continue;

        if (strcmp(argv[0], "exit") == 0) {
            for (i = 0; i < nstopped; i++)      /* 정지된 채 남은 작업 정리 */
                kill(stopped[i], SIGKILL);
            break;
        }
        
        /* cd 는 쉘 자신의 작업 디렉토리를 바꿔야 하므로 fork 하지 않고 여기서 처리 */
        if (strcmp(argv[0], "cd") == 0) {
            my_cd(narg, argv);
            continue;
        }

        /* fg: Ctrl-Z 로 정지된 작업을 SIGCONT 로 다시 실행하고 기다림 */
        if (strcmp(argv[0], "fg") == 0) {
            if (nstopped == 0) {
                fprintf(stderr, "fg: 정지된 작업이 없습니다\n");
                continue;
            }
            n = nstopped;
            nstopped = 0;
            got_tstp = 0;
            for (i = 0; i < n; i++) {
                pids[i] = stopped[i];
                kill(pids[i], SIGCONT);
            }
            printf("[%d] 다시 실행\n", pids[0]);
            wait_fg(pids, n);
            continue;
        }

        bg = 0;
        if (strcmp(argv[narg - 1], "&") == 0) {
            bg = 1;
            argv[narg - 1] = NULL;
            narg--;
        }

        got_tstp = 0;                           /* 이전에 눌렀던 Ctrl-Z 표시 지우기 */

        for (i = 0; i < narg; i++) {
            if (strcmp(argv[i], "|") == 0)
                break;
        }

        if (i < narg) {
            argv[i] = NULL;
            for (j = 0; argv[i + 1 + j] != NULL; j++)
                argv2[j] = argv[i + 1 + j];
            argv2[j] = NULL;

            pipe(p);
            pid = fork();
            if (pid == 0) {
                set_child_signals(bg);
                dup2(p[1], 1);
                close(p[0]);
                close(p[1]);
                run(i, argv);
            }
            pid2 = fork();
            if (pid2 == 0) {
                set_child_signals(bg);
                dup2(p[0], 0);
                close(p[0]);
                close(p[1]);
                run(j, argv2);
            }
            close(p[0]);
            close(p[1]);
            if (bg) {                           /* 파이프라인 + & : 기다리지 않고 프롬프트로 */
                printf("[%d] 백그라운드 실행\n", pid2);
            } else {
                pids[0] = pid;
                pids[1] = pid2;
                wait_fg(pids, 2);
            }
            continue;
        }

        pid = fork();
        if (pid == 0) {
            set_child_signals(bg);
            run(narg, argv);
        } else if (pid > 0) {
            if (bg) {
                printf("[%d] 백그라운드 실행\n", pid);
            } else {
                pids[0] = pid;
                wait_fg(pids, 1);
            }
        } else
            perror("fork failed");
    }
    return 0;
}

void run(int narg, char **argv)
{
    int i, fd, n = narg;

    for (i = 0; i < narg; i++) {
        if (argv[i] == NULL)
            break;
        if (strcmp(argv[i], ">") == 0) {
            fd = open(argv[i + 1], O_WRONLY | O_CREAT | O_TRUNC, 0644);
            dup2(fd, 1);
            close(fd);
            argv[i] = NULL;
            if (i < n)
                n = i;
            i++;
        }
        else if (strcmp(argv[i], "<") == 0) {
            fd = open(argv[i + 1], O_RDONLY);
            if (fd == -1) {
                perror("open");
                exit(1);
            }
            dup2(fd, 0);
            close(fd);
            argv[i] = NULL;
            if (i < n)
                n = i;
            i++;
        }
    }
    narg = n;

    // 윤동현
    if (strcmp(argv[0], "mv") == 0) exit(my_mv(narg, argv));
    if (strcmp(argv[0], "cat") == 0) exit(my_cat(narg, argv));
    if (strcmp(argv[0], "grep") == 0) exit(my_grep(narg, argv));

    // 강원식 
    if (strcmp(argv[0], "rmdir") == 0) exit(my_rmdir(narg, argv));
    if (strcmp(argv[0], "ln") == 0) exit(my_ln(narg, argv));
    if (strcmp(argv[0], "cp") == 0) exit(my_cp(narg, argv));
    if (strcmp(argv[0], "rm") == 0) exit(my_rm(narg, argv));

    // 김민종 
    if (strcmp(argv[0], "ls") == 0) exit(my_ls(narg, argv));
    if (strcmp(argv[0], "pwd") == 0) exit(my_pwd(narg, argv));
    if (strcmp(argv[0], "mkdir") == 0) exit(my_mkdir(narg, argv));


    execvp(argv[0], argv);
    perror("execvp");
    exit(1);
}

/* Ctrl-Z(SIGTSTP) 핸들러: 받았다는 표시만 함 */
void tstp_handler(int signo)
{
    got_tstp = 1;
}

/* sigaction 으로 시그널 처리 방법을 설정 */
void set_signal(int signo, void (*func)(int))
{
    struct sigaction act;

    act.sa_handler = func;
    sigfillset(&(act.sa_mask));
    act.sa_flags = 0;
    sigaction(signo, &act, NULL);
}

/* fork 직후 자식에서 호출
 * 포그라운드: Ctrl-C/Ctrl-\/Ctrl-Z 에 종료·정지되도록 기본 동작(SIG_DFL) 복원
 * 백그라운드: Ctrl-C/Ctrl-\/Ctrl-Z 를 모두 무시 */
void set_child_signals(int bg)
{
    if (bg) {
        set_signal(SIGINT, SIG_IGN);
        set_signal(SIGQUIT, SIG_IGN);
        set_signal(SIGTSTP, SIG_IGN);
    } else {
        set_signal(SIGINT, SIG_DFL);
        set_signal(SIGQUIT, SIG_DFL);
        set_signal(SIGTSTP, SIG_DFL);
    }
}

/* 포그라운드 자식들을 기다림
 * 자식이 끝나지 않았으면 잠깐 쉬었다가 다시 검사하면서 Ctrl-Z 를 받았는지 확인
 * Ctrl-Z 를 받으면 끝나지 않은 자식들의 PID 를 기억해 두고
 * 프롬프트로 돌아가며, fg 가 kill(SIGCONT) 로 다시 실행 */
void wait_fg(pid_t *pids, int n)
{
    int i, j, status;
    pid_t r;

    for (i = 0; i < n; i++) {
        while ((r = waitpid(pids[i], &status, WNOHANG)) == 0) {
            if (got_tstp) {                         /* Ctrl-Z */
                got_tstp = 0;
                nstopped = 0;
                for (j = i; j < n; j++)
                    stopped[nstopped++] = pids[j];
                printf("\n[%d] 정지됨 (fg 로 다시 실행)\n", stopped[0]);
                return;
            }
            usleep(10000);                          /* 0.01 초 쉬고 다시 검사 */
        }
        if (r == -1)
            continue;                               /* 이미 회수된 자식 */
        if (!WIFEXITED(status))                     /* Ctrl-C, Ctrl-\ 등으로 종료 */
            printf("\n");
    }
}

int getargs(char *cmd, char **argv)
{
    int narg = 0;

    while (*cmd) {
        if (*cmd == ' ' || *cmd == '\t')
            *cmd++ = '\0';
        else {
            argv[narg++] = cmd++;
            while (*cmd != '\0' && *cmd != ' ' && *cmd != '\t')
                cmd++;
        }
    }
    argv[narg] = NULL;
    return narg;
}
