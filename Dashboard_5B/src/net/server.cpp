#ifdef ARDUINO

#include "server.h"

#include <esp_heap_caps.h>
#include <freertos/idf_additions.h>

namespace {

constexpr BaseType_t CORE = 0; // CPU1 belongs to the screen and to the requests for the ECU
constexpr UBaseType_t SERVER_PRIORITY = 3, WORKER_PRIORITY = 2;
constexpr uint32_t SERVER_STACK = 6144, FILES_STACK = 6144, LIVE_STACK = 6144;
constexpr uint16_t SOCKETS = 5;

const char *statusLine(int code) { // kept by the server until the answer leaves
    switch (code) {
        case 200: return "200 OK";
        case 400: return "400 Bad Request";
        case 401: return "401 Unauthorized";
        case 403: return "403 Forbidden";
        case 404: return "404 Not Found";
        case 413: return "413 Content Too Large";
        case 503: return "503 Service Unavailable";
        default: return "409 Conflict";
    }
}

class Exchange final : public HttpExchange {
public:
    explicit Exchange(httpd_req_t *request) : request_(request) {}
    const char *method() override {
        return request_->method == HTTP_GET ? "GET" : request_->method == HTTP_POST ? "POST" : request_->method == HTTP_PUT ? "PUT" : "";
    }
    const char *target() override { return request_->uri; }
    bool header(const char *name, char *out, size_t size) override {
        const bool good = httpd_req_get_hdr_value_str(request_, name, out, size) == ESP_OK;
        if (!good) out[0] = '\0';
        return good;
    }
    uint32_t bodySize() override { return static_cast<uint32_t>(request_->content_len); }
    int read(char *out, size_t size) override {
        const int got = httpd_req_recv(request_, out, size);
        broken_ = broken_ || got < 1;
        return got;
    }
    bool begin(int code, const char *type) override {
        return httpd_resp_set_status(request_, statusLine(code)) == ESP_OK && httpd_resp_set_type(request_, type) == ESP_OK;
    }
    bool write(const void *data, size_t size) override {
        if (size == 0) return true; // for the server an empty part is the end
        broken_ = broken_ || httpd_resp_send_chunk(request_, static_cast<const char *>(data), static_cast<ssize_t>(size)) != ESP_OK;
        return !broken_;
    }
    void end() override { ended_ = !broken_ && httpd_resp_send_chunk(request_, nullptr, 0) == ESP_OK; }
    bool good() const { return ended_ && !broken_; }

private:
    httpd_req_t *request_;
    bool broken_ = false, ended_ = false;
};

} // namespace

// In the task of the server. ESP_FAIL closes the connection.
esp_err_t NetServer::onRequest(httpd_req_t *request) {
    auto &self = *static_cast<NetServer *>(request->user_ctx);
    Exchange http(request);
    const ApiJob job = self.api_.handle(http);
    if (job == ApiJob::None) return http.good() ? ESP_OK : ESP_FAIL;
    Work work;
    work.job = job;
    xSemaphoreTake(self.gate_, portMAX_DELAY);
    bool sent = !self.closing_ && httpd_req_async_handler_begin(request, &work.request) == ESP_OK;
    if (sent && xQueueSend(self.workers_[job == ApiJob::Live ? LIVE : FILES].queue, &work, 0) != pdTRUE) {
        httpd_req_async_handler_complete(work.request);
        sent = false;
    }
    xSemaphoreGive(self.gate_);
    if (sent) return ESP_OK;
    self.api_.drop(job, http);
    return http.good() ? ESP_OK : ESP_FAIL;
}

void NetServer::workerTask(void *context) {
    auto &worker = *static_cast<Worker *>(context);
    NetServer &self = *worker.server;
    for (Work work; xQueueReceive(worker.queue, &work, portMAX_DELAY) == pdTRUE && work.job != ApiJob::None;) {
        Exchange http(work.request);
        self.api_.run(work.job, http);
        const int socket = httpd_req_to_sockfd(work.request);
        httpd_req_async_handler_complete(work.request);
        if (!http.good()) httpd_sess_trigger_close(self.server_, socket); // the PC must not wait for the rest
    }
    xSemaphoreGive(worker.ended);
    vTaskSuspend(nullptr); // stopWorker() deletes it, with its memory
}

bool NetServer::startWorker(Worker &worker, const char *name, uint32_t stack) {
    worker.server = this;
    worker.queue = xQueueCreate(2, sizeof(Work));
    worker.ended = xSemaphoreCreateBinary();
    return worker.queue != nullptr && worker.ended != nullptr &&
           xTaskCreatePinnedToCoreWithCaps(workerTask, name, stack, &worker, WORKER_PRIORITY, &worker.task, CORE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
}

void NetServer::stopWorker(Worker &worker) {
    if (worker.task != nullptr) {
        const Work last;
        xQueueSend(worker.queue, &last, portMAX_DELAY);
        xSemaphoreTake(worker.ended, portMAX_DELAY);
        vTaskDeleteWithCaps(worker.task);
    }
    if (worker.queue != nullptr) vQueueDelete(worker.queue);
    if (worker.ended != nullptr) vSemaphoreDelete(worker.ended);
    worker = Worker();
}

bool NetServer::start() {
    if (server_ != nullptr) return true;
    if (gate_ == nullptr) gate_ = xSemaphoreCreateMutex();
    closing_ = false;
    // The stacks are in the PSRAM: none of these tasks writes in the flash. The settings are written
    // by the network task and a new version by a task of its own (src/net/network.cpp).
    bool good = gate_ != nullptr && startWorker(workers_[FILES], "net_files", FILES_STACK) && startWorker(workers_[LIVE], "net_live", LIVE_STACK);
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.task_priority = SERVER_PRIORITY;
    config.core_id = CORE;
    config.stack_size = SERVER_STACK;
    config.task_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    config.max_open_sockets = SOCKETS;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 10;
    config.send_wait_timeout = 10;
    config.uri_match_fn = [](const char *, const char *, size_t) { return true; }; // the list is in api.cpp
    good = good && httpd_start(&server_, &config) == ESP_OK;
    for (const httpd_method_t method : {HTTP_GET, HTTP_POST, HTTP_PUT}) {
        const httpd_uri_t all = {.uri = "/", .method = method, .handler = onRequest, .user_ctx = this};
        good = good && httpd_register_uri_handler(server_, &all) == ESP_OK;
    }
    if (!good) stop();
    return good;
}

void NetServer::stop() {
    if (gate_ != nullptr) {
        xSemaphoreTake(gate_, portMAX_DELAY);
        closing_ = true;
        xSemaphoreGive(gate_);
    }
    for (Worker &worker : workers_) stopWorker(worker);
    if (server_ != nullptr) httpd_stop(server_);
    server_ = nullptr;
}

#endif // ARDUINO
