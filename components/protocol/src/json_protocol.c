#include "json_protocol.h"

#include <string.h>
#include "cJSON.h"

#define MAX_USER_ID 49

// ==================== 解析远程命令 ====================

int json_parse_command(
    const char *data,
    remote_cmd_t *cmd)
{
    if (data == NULL || cmd == NULL) {
        return -1;
    }

    cmd->type = REMOTE_CMD_UNKNOWN;
    cmd->id = 0;

    cJSON *root = cJSON_ParseWithOpts(
        data, NULL, true
    );

    if (root == NULL) {
        return -2;
    }

    cJSON *item = cJSON_GetObjectItemCaseSensitive(
        root, "cmd"
    );

    if (!cJSON_IsObject(root) ||
        !cJSON_IsString(item)) {

        cJSON_Delete(root);
        return -3;
    }

    // 判断命令类型
    if (strcmp(item->valuestring, "count") == 0) {

        cmd->type = REMOTE_CMD_COUNT;

    } else if (
        strcmp(item->valuestring, "enroll") == 0) {

        cmd->type = REMOTE_CMD_ENROLL;

    } else if (
        strcmp(item->valuestring, "delete") == 0) {

        cmd->type = REMOTE_CMD_DELETE;

    } else {

        cJSON_Delete(root);
        return -4;
    }

    // 录入和删除必须携带ID
    if (cmd->type == REMOTE_CMD_ENROLL ||
        cmd->type == REMOTE_CMD_DELETE) {

        cJSON *id_item =
            cJSON_GetObjectItemCaseSensitive(
                root, "id"
            );

        if (!cJSON_IsNumber(id_item)) {

            cJSON_Delete(root);
            return -5;
        }

        double id = id_item->valuedouble;

        // 检查ID范围
        if (!(id >= 0 && id <= MAX_USER_ID)) {

            cJSON_Delete(root);
            return -6;
        }

        // 禁止小数ID
        if (id != (uint16_t)id) {

            cJSON_Delete(root);
            return -6;
        }

        cmd->id = (uint16_t)id;
    }

    cJSON_Delete(root);

    return 0;
}

// ==================== 查询结果封装 ====================

int json_build_count_response(
    bool success,
    uint16_t count,
    int error_code,
    char *buffer,
    size_t buffer_size)
{
    if (buffer == NULL || buffer_size == 0) {
        return -1;
    }

    cJSON *root = cJSON_CreateObject();

    if (root == NULL) {
        return -2;
    }

    bool ok =
        cJSON_AddStringToObject(
            root, "cmd", "count"
        ) != NULL &&

        cJSON_AddBoolToObject(
            root, "success", success
        ) != NULL;

    if (ok && success) {

        ok = cJSON_AddNumberToObject(
            root, "count", count
        ) != NULL;

    } else if (ok) {

        ok = cJSON_AddNumberToObject(
            root, "error_code", error_code
        ) != NULL;
    }

    if (ok) {

        ok = cJSON_PrintPreallocated(
            root,
            buffer,
            buffer_size,
            false
        );
    }

    cJSON_Delete(root);

    return ok ? 0 : -3;
}

// ==================== 管理结果封装 ====================

int json_build_manage_response(
    const char *cmd,
    uint16_t id,
    bool success,
    int error_code,
    char *buffer,
    size_t buffer_size)
{
    if (cmd == NULL ||
        buffer == NULL ||
        buffer_size == 0) {

        return -1;
    }

    cJSON *root = cJSON_CreateObject();

    if (root == NULL) {
        return -2;
    }

    bool ok =
        cJSON_AddStringToObject(
            root, "cmd", cmd
        ) != NULL &&

        cJSON_AddNumberToObject(
            root, "id", id
        ) != NULL &&

        cJSON_AddBoolToObject(
            root, "success", success
        ) != NULL;

    if (ok && !success) {

        ok = cJSON_AddNumberToObject(
            root,
            "error_code",
            error_code
        ) != NULL;
    }

    if (ok) {

        ok = cJSON_PrintPreallocated(
            root,
            buffer,
            buffer_size,
            false
        );
    }

    cJSON_Delete(root);

    return ok ? 0 : -3;
}

// ==================== 指纹事件封装 ====================

int json_build_fingerprint_event(
    const char *status,
    uint16_t user_id,
    uint16_t score,
    int error_code,
    int64_t timestamp_us,
    char *buffer,
    size_t buffer_size)
{
    if (status == NULL ||
        buffer == NULL ||
        buffer_size == 0) {

        return -1;
    }

    cJSON *root = cJSON_CreateObject();

    if (root == NULL) {
        return -2;
    }

    bool matched =
        strcmp(status, "matched") == 0;

    bool ok =
        cJSON_AddStringToObject(
            root, "event", "fingerprint"
        ) != NULL &&

        cJSON_AddStringToObject(
            root, "status", status
        ) != NULL &&

        cJSON_AddNumberToObject(
            root,
            "uptime_ms",
            (double)(timestamp_us / 1000)
        ) != NULL;

    if (ok && matched) {

        ok =
            cJSON_AddNumberToObject(
                root, "user_id", user_id
            ) != NULL &&

            cJSON_AddNumberToObject(
                root, "score", score
            ) != NULL;

    } else if (ok) {

        ok = cJSON_AddNumberToObject(
            root, "error_code", error_code
        ) != NULL;
    }

    if (ok) {

        ok = cJSON_PrintPreallocated(
            root,
            buffer,
            buffer_size,
            false
        );
    }

    cJSON_Delete(root);

    return ok ? 0 : -3;
}