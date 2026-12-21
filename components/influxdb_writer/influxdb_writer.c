#include "influxdb_writer.h"

#include <string.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "lwip/netdb.h"
#include "lwip/inet.h"
#include <sys/socket.h>

static const char *TAG = "influxdb";

/* ===========================================
 * 🔐 凭证配置 - 支持本地开发模式
 * =========================================== 
 * 
 * 配置优先级：
 * 1. credentials.local.h (本地开发，真实凭证) - 推荐
 * 2. 默认占位符 (公开代码，需手动替换)
 */

// 尝试检测并包含本地配置文件
#define USE_LOCAL_CREDENTIALS_INFLUX 0  // 默认不使用

#ifdef __has_include
    // 🔑 关键：使用相对路径 ../../ 指向项目根目录
    #if __has_include("../../credentials.local.h")
        #ifndef CREDENTIALS_LOCAL_H
            #include "../../credentials.local.h"
        #endif
        #undef USE_LOCAL_CREDENTIALS_INFLUX
        #define USE_LOCAL_CREDENTIALS_INFLUX 1
    #elif __has_include("credentials.local.h")
        // 备用：尝试当前目录
        #ifndef CREDENTIALS_LOCAL_H
            #include "credentials.local.h"
        #endif
        #undef USE_LOCAL_CREDENTIALS_INFLUX
        #define USE_LOCAL_CREDENTIALS_INFLUX 1
    #endif
#endif

// 回退方案：如果 __has_include 不可用或失败
#if !USE_LOCAL_CREDENTIALS_INFLUX
    #ifndef CREDENTIALS_LOCAL_H
        // 先尝试项目根目录
        #include "../../credentials.local.h"
    #endif
    // 检查是否成功定义了必要的宏
    #ifdef LOCAL_INFLUXDB_URL
        #undef USE_LOCAL_CREDENTIALS_INFLUX
        #define USE_LOCAL_CREDENTIALS_INFLUX 1
    #else
        // 再尝试当前目录
        #ifndef CREDENTIALS_LOCAL_H
            #include "credentials.local.h"
        #endif
        #ifdef LOCAL_INFLUXDB_URL
            #undef USE_LOCAL_CREDENTIALS_INFLUX
            #define USE_LOCAL_CREDENTIALS_INFLUX 1
        #endif
    #endif
#endif

// 最终确定使用哪个配置源
#if USE_LOCAL_CREDENTIALS_INFLUX
    /* ✅ 使用本地凭证配置（从 credentials.local.h） */
    #ifdef LOCAL_INFLUXDB_URL
        #define INFLUXDB_URL    LOCAL_INFLUXDB_URL
    #else
        #define INFLUXDB_URL    "https://YOUR_INFLUXDB_URL"
    #endif
    
    #ifdef LOCAL_INFLUXDB_HOST
        #define INFLUXDB_HOST   LOCAL_INFLUXDB_HOST
    #else
        #define INFLUXDB_HOST   "YOUR_INFLUXDB_URL"
    #endif
    
    #ifdef LOCAL_INFLUXDB_ORG
        #define INFLUXDB_ORG    LOCAL_INFLUXDB_ORG
    #else
        #define INFLUXDB_ORG    "YOUR_ORG_NAME"
    #endif
    
    #ifdef LOCAL_INFLUXDB_BUCKET
        #define INFLUXDB_BUCKET LOCAL_INFLUXDB_BUCKET
    #else
        #define INFLUXDB_BUCKET "sensor_data"
    #endif
    
    #ifdef LOCAL_INFLUXDB_TOKEN
        #define INFLUXDB_TOKEN  LOCAL_INFLUXDB_TOKEN
    #else
        #define INFLUXDB_TOKEN  "YOUR_INFLUXDB_TOKEN"
    #endif
    
    #pragma message ("✅ InfluxDB: 使用 credentials.local.h 中的配置")
#else
    /* ⚠️ 使用默认占位符（未找到 credentials.local.h 或其中未定义必要宏） */
    #define INFLUXDB_URL    "https://YOUR_INFLUXDB_URL"
    #define INFLUXDB_HOST   "YOUR_INFLUXDB_URL"
    #define INFLUXDB_ORG    "YOUR_ORG_NAME"
    #define INFLUXDB_BUCKET "sensor_data"
    #define INFLUXDB_TOKEN  "YOUR_INFLUXDB_TOKEN"
    
    #warning "⚠️ InfluxDB: 未检测到 credentials.local.h，使用默认占位符"
    #warning "   解决方案: 运行 bash scripts/setup-credentials.sh 或手动创建 credentials.local.h"
#endif

#define INFLUXDB_TASK_STACK  8192
#define INFLUXDB_TASK_PRIO   5
#define INFLUXDB_QUEUE_LEN   16

#define MAX_RETRY_ATTEMPTS       3
#define RETRY_BASE_DELAY_MS     1000
#define DNS_CACHE_TTL_MS       300000
#define SUCCESS_THRESHOLD       3

static char s_write_url[256];
static QueueHandle_t s_queue = NULL;

static char s_cached_ip[16] = {0};
static int64_t s_dns_cache_time = 0;
static int s_consecutive_successes = 0;
static bool s_skip_dns_check = false;

static bool dns_is_cached(void)
{
    if (s_cached_ip[0] == '\0') {
        return false;
    }
    int64_t now = esp_timer_get_time() / 1000;
    return (now - s_dns_cache_time) < DNS_CACHE_TTL_MS;
}

static bool resolve_dns_with_cache(const char *hostname, char *ip_out, size_t ip_len)
{
    if (dns_is_cached()) {
        strncpy(ip_out, s_cached_ip, ip_len - 1);
        ip_out[ip_len - 1] = '\0';
        return true;
    }

    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM };
    struct addrinfo *res = NULL;
    int rc = getaddrinfo(hostname, NULL, &hints, &res);

    if (rc == 0 && res != NULL) {
        struct sockaddr_in *sa = (struct sockaddr_in *)res->ai_addr;
        const char *ip = inet_ntoa(sa->sin_addr);
        strncpy(s_cached_ip, ip, sizeof(s_cached_ip) - 1);
        s_cached_ip[sizeof(s_cached_ip) - 1] = '\0';
        s_dns_cache_time = esp_timer_get_time() / 1000;

        strncpy(ip_out, s_cached_ip, ip_len - 1);
        ip_out[ip_len - 1] = '\0';

        ESP_LOGI(TAG, "DNS cached: %s -> %s (TTL=%ds)", hostname, s_cached_ip, DNS_CACHE_TTL_MS / 1000);
        freeaddrinfo(res);
        return true;
    } else {
        ESP_LOGW(TAG, "DNS resolution failed: %s (error %d)", hostname, rc);
        if (rc == 202 && s_consecutive_successes >= SUCCESS_THRESHOLD) {
            ESP_LOGI(TAG, "DNS error 202 but connection stable, skipping future pre-checks");
            s_skip_dns_check = true;
        }
        return false;
    }
}

static void invalidate_dns_cache(void)
{
    s_cached_ip[0] = '\0';
    s_dns_cache_time = 0;
    s_consecutive_successes = 0;
    s_skip_dns_check = false;
    ESP_LOGW(TAG, "DNS cache invalidated - will resolve on next request");
}

static esp_err_t perform_http_request(const char *body, int body_len, int attempt)
{
    esp_http_client_config_t config = {
        .url = s_write_url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 15000 + (attempt * 5000),
        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        return ESP_FAIL;
    }

    esp_http_client_set_header(client, "Authorization", "Token " INFLUXDB_TOKEN);
    esp_http_client_set_header(client, "Content-Type", "text/plain; charset=utf-8");
    esp_http_client_set_post_field(client, body, body_len);

    esp_err_t err = esp_http_client_perform(client);

    if (err == ESP_OK) {
        int status = esp_http_client_get_status_code(client);
        if (status == 204) {
            s_consecutive_successes++;
            ESP_LOGI(TAG, "✅ Data written to InfluxDB (success #%d)", s_consecutive_successes);
        } else {
            s_consecutive_successes = 0;
            ESP_LOGW(TAG, "InfluxDB returned status %d (attempt %d/%d)", status, attempt + 1, MAX_RETRY_ATTEMPTS);
            err = ESP_FAIL;
        }
    } else {
        s_consecutive_successes = 0;
        ESP_LOGW(TAG, "HTTP request failed: %s (attempt %d/%d)", esp_err_to_name(err), attempt + 1, MAX_RETRY_ATTEMPTS);
    }

    esp_http_client_cleanup(client);
    return err;
}

static void influxdb_task(void *pvParameters)
{
    mqtt_sensor_data_t data;
    char line[512];
    char body[1024];
    int total_len;
    int len;

    while (1) {
        if (xQueueReceive(s_queue, &data, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        total_len = 0;

        len = snprintf(line, sizeof(line),
            "am2020dy,device=esp32 temp=%.1f,humi=%.1f,pm1=%.1f,pm25=%.1f,pm10=%.1f,tvoc=%.1f,no2=%.1f,hcho=%.1f\n",
            data.am2020dy_temp, data.am2020dy_humi,
            data.am2020dy_pm1, data.am2020dy_pm25, data.am2020dy_pm10,
            data.am2020dy_tvoc, data.am2020dy_no2, data.am2020dy_hcho);
        if (len > 0 && len < (int)sizeof(line)) {
            memcpy(body + total_len, line, len);
            total_len += len;
        }

        if (data.sen_ready) {
            len = snprintf(line, sizeof(line),
                "%s,device=esp32 temp=%.1f,humi=%.1f,pm1=%.1f,pm25=%.1f,pm10=%.1f,tvoc=%.1f,nox=%.1f,hcho=%.1f\n",
                data.sen_name,
                data.sen_temp, data.sen_humi,
                data.sen_pm1, data.sen_pm25, data.sen_pm10,
                data.sen_tvoc, data.sen_nox, data.sen_hcho);
            if (len > 0 && len < (int)sizeof(line)) {
                memcpy(body + total_len, line, len);
                total_len += len;
            }
        }

        if (data.uart_ready) {
            len = snprintf(line, sizeof(line),
                "uart,device=esp32 temp=%.1f,humi=%.1f,pm1=%.1f,pm25=%.1f,pm10=%.1f,tvoc=%.1f,co2=%.1f,pres=%.1f,aq=%u\n",
                data.uart_temp, data.uart_humi,
                data.uart_pm1, data.uart_pm25, data.uart_pm10,
                data.uart_tvoc, data.uart_co2, data.uart_pres, data.uart_aq);
            if (len > 0 && len < (int)sizeof(line)) {
                memcpy(body + total_len, line, len);
                total_len += len;
            }
        }

        if (total_len == 0) {
            continue;
        }

        if (!s_skip_dns_check) {
            char ip_str[16] = {0};
            if (resolve_dns_with_cache(INFLUXDB_HOST, ip_str, sizeof(ip_str))) {
                ESP_LOGD(TAG, "📡 Sending to InfluxDB (%s)...", ip_str);
            } else {
                ESP_LOGW(TAG, "⚠️  DNS resolution failed, will retry HTTP anyway");
            }
        } else {
            ESP_LOGD(TAG, "📡 Sending to InfluxDB (DNS check skipped)...");
        }

        esp_err_t final_err = ESP_FAIL;
        bool success = false;

        for (int attempt = 0; attempt < MAX_RETRY_ATTEMPTS; attempt++) {
            if (attempt > 0) {
                int delay_ms = RETRY_BASE_DELAY_MS * (1 << (attempt - 1));
                delay_ms = (delay_ms > 10000) ? 10000 : delay_ms;
                ESP_LOGW(TAG, "⏳ Retrying in %dms... (attempt %d/%d)", delay_ms, attempt + 1, MAX_RETRY_ATTEMPTS);
                vTaskDelay(pdMS_TO_TICKS(delay_ms));

                if (!s_skip_dns_check && !dns_is_cached()) {
                    char ip_str[16] = {0};
                    resolve_dns_with_cache(INFLUXDB_HOST, ip_str, sizeof(ip_str));
                }
            }

            final_err = perform_http_request(body, total_len, attempt);

            if (final_err == ESP_OK) {
                success = true;
                break;
            }

            if (final_err == ESP_ERR_HTTP_CONNECT || 
                final_err == ESP_ERR_HTTP_WRITE_DATA ||
                final_err == ESP_ERR_HTTP_CONNECTING) {
                invalidate_dns_cache();
            }
        }

        if (!success) {
            ESP_LOGE(TAG, "❌ Failed after %d attempts, dropping data", MAX_RETRY_ATTEMPTS);
        }
    }
}

esp_err_t influxdb_writer_init(void)
{
    snprintf(s_write_url, sizeof(s_write_url),
             "%s/api/v2/write?org=%s&bucket=%s&precision=s",
             INFLUXDB_URL, INFLUXDB_ORG, INFLUXDB_BUCKET);

    s_queue = xQueueCreate(INFLUXDB_QUEUE_LEN, sizeof(mqtt_sensor_data_t));
    if (s_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create queue");
        return ESP_FAIL;
    }

    BaseType_t ret = xTaskCreate(influxdb_task, "influxdb_task",
                                 INFLUXDB_TASK_STACK, NULL,
                                 INFLUXDB_TASK_PRIO, NULL);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Failed to create task");
        vQueueDelete(s_queue);
        s_queue = NULL;
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "🚀 InfluxDB writer initialized with smart retry:");
    ESP_LOGI(TAG, "  📡 URL: %s", INFLUXDB_URL);
    ESP_LOGI(TAG, "  🏢 Org: %s, Bucket: %s", INFLUXDB_ORG, INFLUXDB_BUCKET);
    ESP_LOGI(TAG, "  🔄 Max retries: %d with exponential backoff", MAX_RETRY_ATTEMPTS);
    ESP_LOGI(TAG, "  💾 DNS cache TTL: %ds", DNS_CACHE_TTL_MS / 1000);
    ESP_LOGI(TAG, "  ✅ Auto-skip DNS check after %d consecutive successes", SUCCESS_THRESHOLD);

    return ESP_OK;
}

void influxdb_writer_send(const mqtt_sensor_data_t *data)
{
    if (s_queue == NULL) {
        return;
    }

    mqtt_sensor_data_t copy = *data;
    if (xQueueSend(s_queue, &copy, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Queue full, dropping data point");
    }
}