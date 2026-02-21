#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>

#define MAX_CMD_LEN 1024
#define MAX_ARGS 64
#define HISTORY_SIZE 100


// Trim leading/trailing whitespace
char *trim(char *str) {
    while (*str == ' ') str++;
    char *end = str + strlen(str) - 1;
    while (end > str && (*end == ' ' || *end == '\n')) *end-- = '\0';
    return str;
}

void execute_piped_commands(char *input) {
    char *commands[100];
    int num_cmds = 0;

    char *token = strtok(input, "|");
    while (token && num_cmds < 100) {
        commands[num_cmds++] = token;
        token = strtok(NULL, "|");
    }

    int i;
    int in_fd = 0;
    int pipefd[2];

    for (i = 0; i < num_cmds; ++i) {
        pipe(pipefd);
        pid_t pid = fork();

        if (pid == 0) {
            signal(SIGINT, SIG_DFL);
            
            if (in_fd != 0) {
                dup2(in_fd, STDIN_FILENO);
                close(in_fd);
            }
            if (i != num_cmds - 1) {
                dup2(pipefd[1], STDOUT_FILENO);
            }
            close(pipefd[0]);
            close(pipefd[1]);

            char *args[100];
            int arg_idx = 0;
            char *arg = strtok(commands[i], " \t\n");
            while (arg && arg_idx < 99) {
                args[arg_idx++] = arg;
                arg = strtok(NULL, " \t\n");
            }
            args[arg_idx] = NULL;

            execvp(args[0], args);
            perror("exec failed");
            exit(EXIT_FAILURE);
        } else {
            wait(NULL);
            close(pipefd[1]);
            if (in_fd != 0) close(in_fd);
            in_fd = pipefd[0];
        }
    }
}

int execute_command_with_redirection(char *input) {
    char *args[MAX_ARGS];
    int in_redirect = 0, out_redirect = 0, append_redirect = 0;
    char *infile = NULL, *outfile = NULL;

    char *append_pos = strstr(input, ">>");
    if (append_pos) {
        *append_pos = '\0';
        outfile = strtok(append_pos + 2, " \t\n");
        append_redirect = 1;
    } else {
        char *out_pos = strchr(input, '>');
        if (out_pos) {
            *out_pos = '\0';
            outfile = strtok(out_pos + 1, " \t\n");
            out_redirect = 1;
        }
    }

    char *in_pos = strchr(input, '<');
    if (in_pos) {
        *in_pos = '\0';
        infile = strtok(in_pos + 1, " \t\n");
        in_redirect = 1;
    }

    int arg_count = 0;
    char *token = strtok(input, " \t\n");
    while (token && arg_count < MAX_ARGS - 1) {
        args[arg_count++] = token;
        token = strtok(NULL, " \t\n");
    }
    args[arg_count] = NULL;

    pid_t pid = fork();
    if (pid == 0) {
        signal(SIGINT, SIG_DFL);
        
        if (in_redirect) {
            int fd = open(infile, O_RDONLY);
            if (fd < 0) {
                perror("Input file error");
                exit(EXIT_FAILURE);
            }
            dup2(fd, STDIN_FILENO);
            close(fd);
        }

        if (out_redirect) {
            int fd = open(outfile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd < 0) {
                perror("Output file error");
                exit(EXIT_FAILURE);
            }
            dup2(fd, STDOUT_FILENO);
            close(fd);
        }

        if (append_redirect) {
            int fd = open(outfile, O_WRONLY | O_CREAT | O_APPEND, 0644);
            if (fd < 0) {
                perror("Append file error");
                exit(EXIT_FAILURE);
            }
            dup2(fd, STDOUT_FILENO);
            close(fd);
        }

        execvp(args[0], args);
        perror("Command error");
        exit(EXIT_FAILURE);
    } else if (pid > 0) {
        int status;
        waitpid(pid, &status, 0);
        return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    } else {
        perror("fork failed");
        return 1;
    }
}

void process_line(char *line) {
    char *cmd_ptr = line;
    int run_next = 1;
    int is_and = 0;
    
    while (*cmd_ptr) {
        char *cmd = cmd_ptr;
        char *sep = NULL;
  
        while (*cmd_ptr) {
            if (cmd_ptr[0] == ';') {
                sep = cmd_ptr;
                break;
            }
            if (cmd_ptr[0] == '&' && cmd_ptr[1] == '&') {
                sep = cmd_ptr;
                break;
            }
            cmd_ptr++;
        }

        if (sep) {
            if (sep[0] == '&' && sep[1] == '&') {
                is_and = 1;
                *sep = '\0';
                cmd_ptr = sep + 2;
            } else if (sep[0] == ';') {
                *sep = '\0';
                cmd_ptr = sep + 1;
            }
        }

        cmd = trim(cmd);
        if (*cmd != '\0') {
            if (run_next) {
                if (strchr(cmd, '|')) {
                    execute_piped_commands(cmd);
                    run_next = 1;
                } else {
                    int status = execute_command_with_redirection(cmd);
                    run_next = is_and ? (status == 0) : 1;
                }
            }
        }

        if (!sep) break;
    }
}

//History of executed Commands
char *history[HISTORY_SIZE];
int history_count = 0;

void add_to_history(const char *cmd) {
    if (history_count < HISTORY_SIZE) {
        history[history_count++] = strdup(cmd);
    } else {
        free(history[0]);
        for (int i = 1; i < HISTORY_SIZE; i++) {
            history[i - 1] = history[i];
        }
        history[HISTORY_SIZE - 1] = strdup(cmd);
    }
}

void print_history() {
    for (int i = 0; i < history_count; i++) {
        printf("%d: %s\n", i + 1, history[i]);
    }
}


//Signal Handling

void handle_sigint(int sig) {
    write(STDOUT_FILENO, "\n", 1);
}

void setup_signal_handling() {
    struct sigaction sa;
    sa.sa_handler = handle_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGINT, &sa, NULL);
}



void run_shell() {
    char input[MAX_CMD_LEN];

    while (1) {
        printf("sh> ");
        fflush(stdout);

        if (fgets(input, MAX_CMD_LEN, stdin) == NULL) break;
        input[strcspn(input, "\n")] = '\0';
        
        char *trimmed = trim(input);
        if (strlen(trimmed) == 0) continue;

        if (strcmp(trimmed, "exit") == 0) break;

        if (strcmp(trimmed, "history") == 0) {
            print_history();
            continue;
          }

        add_to_history(trimmed);
        
        process_line(input);
    }
}

int main() {
    setup_signal_handling();
    run_shell();
    return 0;
}

