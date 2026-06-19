/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>
#include <zephyr/zbus/proxy_agent/zbus_proxy_agent_ipc.h>
#include <zephyr/zbus/proxy_agent/zbus_proxy_agent.h>

#include <string.h>

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(zpi, CONFIG_ZBUS_PROXY_AGENT_IPC_LOG_LEVEL);

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
#define ZBUS_PROXY_IPC_RCA_FIRST_N 8
#define ZBUS_PROXY_IPC_RCA_COUNTER_PERIOD_MS 5000U

static atomic_t zbus_proxy_ipc_rca_bound_count;
static atomic_t zbus_proxy_ipc_rca_unbound_count;
static atomic_t zbus_proxy_ipc_rca_error_count;
static atomic_t zbus_proxy_ipc_rca_send_count;
static atomic_t zbus_proxy_ipc_rca_send_fail_count;
static atomic_t zbus_proxy_ipc_rca_recv_begin_count;
static atomic_t zbus_proxy_ipc_rca_recv_done_count;
static uint32_t zbus_proxy_ipc_rca_last_counter_ms;

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_ROLE_APPCPU)
static atomic_t zbus_proxy_ipc_rca_postrx_recv_enter_count;
static atomic_t zbus_proxy_ipc_rca_postrx_recv_return_count;
#endif

static const char *zbus_proxy_ipc_rca_name_code(const char *name)
{
	if (name == NULL) {
		return "?";
	}

	if (strcmp(name, "body_zbus_proxy_diag_agent_ipc_ept") == 0) {
		return "zp";
	}
	if (strcmp(name, "ipc0") == 0) {
		return "ipc";
	}
	if (strcmp(name, "body_diag_req_chan") == 0) {
		return "dq";
	}
	if (strcmp(name, "body_diag_rsp_chan") == 0) {
		return "dr";
	}
	if (strcmp(name, "buttons_chan") == 0) {
		return "btn";
	}
	if (strcmp(name, "battery_level_chan") == 0) {
		return "bl";
	}
	if (strcmp(name, "battery_status_chan") == 0) {
		return "bs";
	}

	return "?";
}

static const char *zbus_proxy_ipc_rca_reason_code(const char *reason)
{
	if (reason == NULL) {
		return "per";
	}

	if (strcmp(reason, "send") == 0) {
		return "s";
	}
	if (strcmp(reason, "send_fail") == 0) {
		return "sf";
	}
	if (strcmp(reason, "recv") == 0) {
		return "r";
	}

	return "?";
}

static unsigned int zbus_proxy_ipc_rca_bound_flag(struct zbus_proxy_agent_ipc_data *ipc_data)
{
	return ipc_data != NULL ? (unsigned int)ipc_data->bound : 0U;
}

static bool zbus_proxy_ipc_rca_first_n(atomic_t *counter)
{
	return (atomic_inc(counter) + 1) <= ZBUS_PROXY_IPC_RCA_FIRST_N;
}

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_ROLE_APPCPU)
static void zbus_proxy_ipc_rca_postrx_recv_marker(const char *stage,
						  struct zbus_proxy_agent_ipc_data *ipc_data,
						  const struct zbus_proxy_msg *msg, int ret,
						  atomic_t *counter)
{
	if (!zbus_proxy_ipc_rca_first_n(counter)) {
		return;
	}

	printk("PRX s=%s c=%s r=%d p=%u\n", stage != NULL ? stage : "?",
	       zbus_proxy_ipc_rca_name_code(msg != NULL ? msg->channel_name : NULL), ret, msg != NULL ? (unsigned int)msg->message_size : 0U);
}
#endif

static void zbus_proxy_ipc_rca_maybe_print_counters(struct zbus_proxy_agent_ipc_data *ipc_data,
						    const char *reason, int ret, size_t len)
{
	ARG_UNUSED(ipc_data);
	ARG_UNUSED(ret);
	ARG_UNUSED(len);

	const uint32_t now = k_uptime_get_32();

	if ((now - zbus_proxy_ipc_rca_last_counter_ms) < ZBUS_PROXY_IPC_RCA_COUNTER_PERIOD_MS) {
		return;
	}

	zbus_proxy_ipc_rca_last_counter_ms = now;
	printk("ZIC y=%s s=%d f=%d rb=%d rd=%d er=%d\n",
	       zbus_proxy_ipc_rca_reason_code(reason), (int)atomic_get(&zbus_proxy_ipc_rca_send_count),
	       (int)atomic_get(&zbus_proxy_ipc_rca_send_fail_count), (int)atomic_get(&zbus_proxy_ipc_rca_recv_begin_count),
	       (int)atomic_get(&zbus_proxy_ipc_rca_recv_done_count), (int)atomic_get(&zbus_proxy_ipc_rca_error_count));
}
#endif

static void zpi_b_cb(void *config)
{
	struct zbus_proxy_agent_ipc_data *ipc_data = (struct zbus_proxy_agent_ipc_data *)config;

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	ipc_data->bound = 1U;
#endif
	k_sem_give(&ipc_data->ept_bound_sem);
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	if (zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_bound_count)) {
			printk("ZIB bf=%u\n", zbus_proxy_ipc_rca_bound_flag(ipc_data));
	}
#endif
	LOG_DBG("b");
}

static void zpi_u_cb(void *config)
{
	__maybe_unused struct zbus_proxy_agent_ipc_data *ipc_data = (struct zbus_proxy_agent_ipc_data *)config;

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	ipc_data->bound = 0U;
	if (zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_unbound_count)) {
			printk("ZIU bf=%u\n", zbus_proxy_ipc_rca_bound_flag(ipc_data));
	}
#endif
}

static void zpi_e_cb(const char *error_msg, void *config)
{
	__maybe_unused struct zbus_proxy_agent_ipc_data *ipc_data =
		(struct zbus_proxy_agent_ipc_data *)config;

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	if (zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_error_count)) {
			printk("ZIE er=%s\n", error_msg != NULL ? error_msg : "?");
	}
#endif
	LOG_ERR("IPC error: %s on endpoint %s", error_msg, ipc_data->ept_cfg.name);
}

static void zpi_rx_cb(const void *data, size_t len, void *config)
{
	struct zbus_proxy_agent_ipc_data *ipc_data;
	const struct zbus_proxy_msg *msg;
	int ret;

	CHECKIF(data == NULL) {
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
		zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_recv_begin_count);
#endif
		LOG_ERR("Received invalid data");
		return;
	}
	CHECKIF(len == 0 || len != sizeof(struct zbus_proxy_msg)) {
		LOG_ERR("Received data of invalid length: %zu", len);
		return;
	}

	ipc_data = (struct zbus_proxy_agent_ipc_data *)config;
	msg = (const struct zbus_proxy_msg *)data;
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	const bool print_recv_begin = zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_recv_begin_count);
	if (print_recv_begin) {
			printk("ZRB c=%s p=%u\n", zbus_proxy_ipc_rca_name_code(msg->channel_name), (unsigned int)msg->message_size);
	}
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_ROLE_APPCPU)
	zbus_proxy_ipc_rca_postrx_recv_marker("re", ipc_data, msg, 0,
					      &zbus_proxy_ipc_rca_postrx_recv_enter_count);
#endif
#endif

	if (ipc_data->recv_cb) {
		ret = ipc_data->recv_cb(ipc_data->recv_cb_config_ptr, msg);
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
		const bool print_recv_done = zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_recv_done_count);
		if (print_recv_done) {
				printk("ZRD r=%d c=%s p=%u\n", ret, zbus_proxy_ipc_rca_name_code(msg->channel_name),
				       (unsigned int)msg->message_size);
		}
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_ROLE_APPCPU)
		zbus_proxy_ipc_rca_postrx_recv_marker("rr", ipc_data, msg, ret,
						      &zbus_proxy_ipc_rca_postrx_recv_return_count);
#endif
		zbus_proxy_ipc_rca_maybe_print_counters(ipc_data, "recv", ret, len);
#endif
		if (ret < 0) {
			LOG_WRN("Proxy agent receive callback failed for channel '%s': %d",
				msg->channel_name, ret);
		}
	} else {
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
		const bool print_recv_done = zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_recv_done_count);
		if (print_recv_done) {
				printk("ZRD r=%d c=%s p=%u\n", -ENOSYS, zbus_proxy_ipc_rca_name_code(msg->channel_name),
				       (unsigned int)msg->message_size);
		}
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_ROLE_APPCPU)
		zbus_proxy_ipc_rca_postrx_recv_marker("rr", ipc_data, msg, -ENOSYS,
						      &zbus_proxy_ipc_rca_postrx_recv_return_count);
#endif
#endif
	}
}

static int zpi_init(const struct zbus_proxy_agent *agent)
{
	_ZBUS_ASSERT(agent != NULL, "Proxy agent config is NULL in IPC backend init");
	_ZBUS_ASSERT(agent->backend_config != NULL,
		     "Backend configuration is NULL in backend_init");

	int ret;
	const struct zbus_proxy_agent_ipc_config *ipc_config;
	struct zbus_proxy_agent_ipc_data *ipc_data;

	ipc_config = (const struct zbus_proxy_agent_ipc_config *)agent->backend_config;
	ipc_data = ipc_config->data;

	CHECKIF(ipc_config->dev == NULL) {
		LOG_ERR("IPC device is NULL");
		return -ENODEV;
	}
	CHECKIF(ipc_data == NULL) {
		LOG_ERR("IPC runtime data is NULL");
		return -EINVAL;
	}
	CHECKIF(ipc_data->initialized) {
		LOG_ERR("IPC backend for endpoint %s already initialized", ipc_config->ept_name);
		return -EALREADY;
	}

	LOG_DBG("i");
	LOG_DBG("cfg %p %p", (void *)ipc_config, (void *)ipc_config->dev);

	ret = k_sem_init(&ipc_data->ept_bound_sem, 0, 1);
	if (ret < 0) {
		LOG_ERR("Failed to initialize IPC endpoint bound semaphore: %d", ret);
		return ret;
	}

	if (!device_is_ready(ipc_config->dev)) {
		LOG_ERR("IPC device is not ready");
		return -ENODEV;
	}

	ipc_data->ept_cfg.name = ipc_config->ept_name;
	ipc_data->ept_cfg.cb.received = zpi_rx_cb;
	ipc_data->ept_cfg.cb.error = zpi_e_cb;
	ipc_data->ept_cfg.cb.bound = zpi_b_cb;
	ipc_data->ept_cfg.cb.unbound = zpi_u_cb;
	ipc_data->ept_cfg.priv = ipc_data;
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	ipc_data->bound = 0U;
#endif

	ret = ipc_service_open_instance(ipc_config->dev);
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	printk("ZIO r=%d\n", ret);
#endif
	if (ret < 0) {
		LOG_ERR("Failed to open IPC instance %s: %d", ipc_config->dev->name, ret);
		return ret;
	}

	ret = ipc_service_register_endpoint(ipc_config->dev, &ipc_data->ipc_ept,
					    &ipc_data->ept_cfg);
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	printk("ZIG r=%d\n", ret);
#endif
	if (ret < 0) {
		LOG_ERR("Failed to register IPC endpoint %s: %d", ipc_data->ept_cfg.name, ret);
		ipc_service_close_instance(ipc_config->dev);

		return ret;
	}

	ret = k_sem_take(&ipc_data->ept_bound_sem,
			 K_MSEC(CONFIG_ZBUS_PROXY_AGENT_IPC_BIND_TIMEOUT_MS));
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	printk("ZIW r=%d bf=%u\n", ret, zbus_proxy_ipc_rca_bound_flag(ipc_data));
#endif
	if (ret < 0) {
		LOG_ERR("IPC endpoint %s failed to bind within %d ms: %d", ipc_data->ept_cfg.name,
			CONFIG_ZBUS_PROXY_AGENT_IPC_BIND_TIMEOUT_MS, ret);
		ipc_service_deregister_endpoint(&ipc_data->ipc_ept);
		ipc_service_close_instance(ipc_config->dev);

		return ret;
	}
	LOG_DBG("r");
	ipc_data->initialized = 1U;

	return 0;
}

static int zpi_send(const struct zbus_proxy_agent *agent, struct zbus_proxy_msg *msg)
{
	_ZBUS_ASSERT(agent != NULL, "Proxy agent config is NULL in IPC backend send");
	_ZBUS_ASSERT(msg != NULL, "Message is NULL in IPC backend send");

	int ret;
	const struct zbus_proxy_agent_ipc_config *ipc_config;
	struct zbus_proxy_agent_ipc_data *ipc_data;

	ipc_config = (const struct zbus_proxy_agent_ipc_config *)agent->backend_config;
	ipc_data = ipc_config->data;

	LOG_DBG("tx");

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	const bool print_send = zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_send_count);
	if (print_send) {
			printk("ZSB c=%s p=%u\n", zbus_proxy_ipc_rca_name_code(msg->channel_name), (unsigned int)msg->message_size);
	}
#endif
	ret = ipc_service_send(&ipc_data->ipc_ept, msg, sizeof(struct zbus_proxy_msg));
	if (ret != sizeof(struct zbus_proxy_msg)) {
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
		if (zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_send_fail_count)) {
				printk("ZSR r=%d c=%s p=%u\n", ret, zbus_proxy_ipc_rca_name_code(msg->channel_name),
				       (unsigned int)msg->message_size);
		}
		zbus_proxy_ipc_rca_maybe_print_counters(ipc_data, "send_fail", ret, sizeof(struct zbus_proxy_msg));
#endif
		LOG_ERR("Failed to send message via IPC endpoint %s: %d", ipc_data->ept_cfg.name,
			ret);
		return ret < 0 ? ret : -EIO;
	}

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	if (print_send) {
			printk("ZSR r=%d c=%s p=%u\n", ret, zbus_proxy_ipc_rca_name_code(msg->channel_name), (unsigned int)msg->message_size);
	}
	zbus_proxy_ipc_rca_maybe_print_counters(ipc_data, "send", ret, sizeof(struct zbus_proxy_msg));
#endif
	return 0;
}

static int zpi_set_rx_cb(const struct zbus_proxy_agent *agent, zbus_proxy_agent_recv_cb_t recv_cb)
{
	_ZBUS_ASSERT(recv_cb != NULL, "Receive callback is NULL in set_recv_cb for IPC backend");
	_ZBUS_ASSERT(agent != NULL, "Proxy agent config is NULL in set_recv_cb for IPC backend");

	const struct zbus_proxy_agent_ipc_config *ipc_config;
	struct zbus_proxy_agent_ipc_data *ipc_data;

	ipc_config = (const struct zbus_proxy_agent_ipc_config *)agent->backend_config;
	ipc_data = ipc_config->data;

	LOG_DBG("setrx");

	ipc_data->recv_cb = recv_cb;
	ipc_data->recv_cb_config_ptr = agent;

	return 0;
}

const struct zbus_proxy_agent_backend_api zbus_proxy_agent_ipc_backend_api = {
	.backend_init = zpi_init,
	.backend_send = zpi_send,
	.backend_set_recv_cb = zpi_set_rx_cb,
};
