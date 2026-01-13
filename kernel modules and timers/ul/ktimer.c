#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/types.h>

#define DEV_PATH "/dev/mytimer"

volatile sig_atomic_t timer_expired = 0;
char timer_message[256] = {0};

void sigio_handler(int signo) {
    timer_expired = 1;
    // function to be called when singal heard
    //userspace prints message
    printf("%s\n", timer_message);
}

int main(int argc, char *argv[]) {
    int fd;
    char buffer[256] = {0};
    
    if (argc < 2) {
        printf("Usage: %s [-s SEC MESSAGE] [-l] [-m COUNT] [-r]\n", argv[0]);
        return 1;
    }

    fd = open(DEV_PATH, O_RDWR);
    if (fd == -1) {
        return 1;
    }

    //on signal, call sigio handler, on error exit.
    if (signal(SIGIO, sigio_handler) == SIG_ERR) {
        close(fd);
        return 1;
    }
    
    // making process on dev
    if (fcntl(fd, F_SETOWN, getpid()) == -1) {
        close(fd);
        return 1;
    }
    
    //enabling async notificaiton for sigio 
    if (fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | FASYNC) == -1) {
        close(fd);
        return 1;
    }

    if (strcmp(argv[1], "-s") == 0) {
        if (argc != 4) {
            printf("Error: Invalid arguments for '-s'. Expected 3 arguments.\n");
            close(fd);
            return 1;
        }
    
        strncpy(timer_message, argv[3], sizeof(timer_message) - 1);
        timer_message[sizeof(timer_message) - 1] = '\0';
        
        snprintf(buffer, sizeof(buffer), "%s %s %s", argv[1], argv[2], argv[3]); // Format: -s 30 "hello"
    
        if (write(fd, buffer, strlen(buffer)) == -1) {
            if (errno == EBUSY) {
                printf("Cannot add another timer!\n");
            } else {
                perror("Write failed");
            }
            close(fd);
            return 1;
        }
    
        ssize_t bytesRead = read(fd, buffer, sizeof(buffer));
        if (bytesRead > 0) {
            if (strstr(buffer, "was updated") != NULL) {
                printf("%s", buffer); // "timer <message> was updated!"
                close(fd);
                return 0;
            }
        }
        
        //if timer is not expired, timer_expired updated on sigio, pause and wait until signal heard.
        while (!timer_expired) {
            pause();  //pause until signal heard.
        }
    
    } else if (strcmp(argv[1], "-l") == 0) {
        if (argc != 2) {
            printf("Error: Invalid arguments for '-l'. Expected 1 argument.\n");
            close(fd);
            return 1;
        }
    
        snprintf(buffer, sizeof(buffer), "%s", argv[1]); //writing command to kernel to specify args
        if (write(fd, buffer, strlen(buffer)) == -1) {
            perror("Write failed");
            close(fd);
            return 1;
        }
    
        ssize_t bytesRead = read(fd, buffer, sizeof(buffer));
        if (bytesRead == -1) {
            perror("Read failed");
            close(fd);
            return 1;
        } else if (bytesRead > 0) {
            printf("%s", buffer); // print the list of timers, obtained from /dev/mytimer copy_to_user
        }
    
    } else if (strcmp(argv[1], "-m") == 0) {
        if (argc != 3) {
            printf("Error: Invalid arguments for '-m'. Expected 1 argument.\n");
            close(fd);
            return 1;
        }

        snprintf(buffer, sizeof(buffer), "%s %s", argv[1], argv[2]); // Format: -m 3

        if (write(fd, buffer, strlen(buffer)) == -1) {
            perror("Write failed");
            close(fd);
            return 1;
        }
        
    } else if (strcmp(argv[1], "-r") == 0) {
        if (argc != 2) {
            printf("Error: Invalid arguments for '-r'. Expected 1 argument.\n");
            close(fd);
            return 1;
        }
        
        snprintf(buffer, sizeof(buffer), "%s", argv[1]); // Format: -r
        
        if (write(fd, buffer, strlen(buffer)) == -1) {
            perror("Write failed");
            close(fd);
            return 1;
        }
        
    } else {
        printf("Error: Use '-s', '-l', '-m', or '-r'.\n");
        close(fd);
        return 1;
    }

    close(fd);
    return 0;
}