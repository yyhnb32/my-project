#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <time.h>
#include <signal.h>

#define BUF_SIZE 1024
#define TARGET_NUM 3

typedef struct {
    char ip[32];
    int port;
    double bandwidth;
    time_t last_update;   // 新增字段
} target_t;

target_t targets[TARGET_NUM] = {
    {"192.168.1.10", 5001, 0.0, 0},
    {"192.168.1.10", 5002, 0.0, 0},
    {"192.168.1.10", 5003, 0.0, 0}
};

pthread_mutex_t bw_lock = PTHREAD_MUTEX_INITIALIZER;

void* send_thread(void* arg) {
    target_t* t = (target_t*)arg;
    int sock;
    struct sockaddr_in addr;
    char buffer[BUF_SIZE];
    memset(buffer, 'x', BUF_SIZE);
    printf("[Thread %s:%d] Started\n", t->ip, t->port);
    while (1) {
        sock = socket(AF_INET, SOCK_STREAM, 0);
        if (sock < 0) {
       printf("[%s:%d] socket() failed: %s\n", t->ip, t->port, strerror(errno));
            goto clear;
        }

        addr.sin_family = AF_INET;
        addr.sin_port = htons(t->port);
        inet_pton(AF_INET, t->ip, &addr.sin_addr);
        printf("[%s:%d] Trying to connect...\n", t->ip, t->port);

        if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
            perror("connect");
            close(sock);
            goto clear;
        }
     printf("[%s:%d] Connected!\n", t->ip, t->port);
     
        size_t bytes_sent = 0;
        time_t start = time(NULL);

        while (1) {
            ssize_t n = send(sock, buffer, BUF_SIZE, 0);
            if (n <= 0) {
     printf("[%s:%d] send() returned %zd, errno: %s\n", t->ip, t->port, n, strerror(errno));
            break;
            }
            bytes_sent += n;

            time_t now = time(NULL);
            if (now - start >= 1) {
                pthread_mutex_lock(&bw_lock);
                t->bandwidth = (double)bytes_sent * 8 / 1e6;
                t->last_update = now;   // 记录更新时间
                pthread_mutex_unlock(&bw_lock);
                printf("[%s:%d] Bandwidth: %.2f Mbps\n", t->ip, t->port, t->bandwidth);

                bytes_sent = 0;
                start = now;
            }
        }
        close(sock);

clear:
 printf("[%s:%d] Connection lost, clearing bandwidth and retrying...\n", t->ip, t->port);
        pthread_mutex_lock(&bw_lock);
        t->bandwidth = 0.0;
        t->last_update = 0;   // 清零时间戳
        pthread_mutex_unlock(&bw_lock);
        sleep(1);
    }
    return NULL;
}

void* json_thread(void* arg) {
    while (1) {
        FILE* f = fopen("/www/luci-static/bandwidth.json", "w");
        if (f) {
            pthread_mutex_lock(&bw_lock);
            time_t now = time(NULL);

            fprintf(f, "{\n");
            for (int i = 0; i < TARGET_NUM; i++) {
                // 超时强制清零：超过2秒未更新
                if (targets[i].last_update > 0 && (now - targets[i].last_update) > 2) {
                    targets[i].bandwidth = 0.0;
                }

                fprintf(f, "  \"%s:%d\": %.2f%s\n",
                        targets[i].ip, targets[i].port,
                        targets[i].bandwidth,
                        i == TARGET_NUM - 1 ? "" : ",");
            }
            fprintf(f, "}\n");

            pthread_mutex_unlock(&bw_lock);
            fclose(f);
        }
        sleep(1);
    }
    return NULL;
}

int main() {
    signal(SIGPIPE, SIG_IGN);
    pthread_t threads[TARGET_NUM];
    pthread_t json_t;

    for (int i = 0; i < TARGET_NUM; i++) {
        pthread_create(&threads[i], NULL, send_thread, &targets[i]);
    }
    pthread_create(&json_t, NULL, json_thread, NULL);

    for (int i = 0; i < TARGET_NUM; i++) {
        pthread_join(threads[i], NULL);
    }
    pthread_join(json_t, NULL);

    return 0;
}
