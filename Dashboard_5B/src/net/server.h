#pragma once

#include <esp_http_server.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "api.h"

/*
 * The HTTP server of ESP-IDF in front of Api. It only carries bytes: every decision is in api.cpp.
 * Its own task answers the short requests; the long ones go to two workers, one for files and
 * new versions, one for live. Only on the board. Used only by the network task.
 */
class NetServer {
public:
    explicit NetServer(Api &api) : api_(api) {}
    bool start();
    void stop(); // after ApiBoard::stopping() has become true: waits for the answers being sent

private:
    struct Work {
        ApiJob job = ApiJob::None; // None: the worker ends
        httpd_req_t *request = nullptr;
    };
    struct Worker {
        NetServer *server = nullptr;
        TaskHandle_t task = nullptr;
        QueueHandle_t queue = nullptr;
        SemaphoreHandle_t ended = nullptr;
    };
    enum : uint8_t { FILES, LIVE, WORKERS };

    static esp_err_t onRequest(httpd_req_t *request);
    static void workerTask(void *worker);
    bool startWorker(Worker &worker, const char *name, uint32_t stack);
    void stopWorker(Worker &worker);

    Api &api_;
    httpd_handle_t server_ = nullptr;
    Worker workers_[WORKERS];
    SemaphoreHandle_t gate_ = nullptr; // between the last requests and stop()
    bool closing_ = false;
};
