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

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(zbus_proxy_agent_ipc, CONFIG_ZBUS_PROXY_AGENT_IPC_LOG_LEVEL);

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

static const char *zbus_proxy_ipc_rca_role(void)
{
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_ROLE_PROCPU)
	return "procpu";
#elif IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_ROLE_APPCPU)
	return "appcpu";
#else
	return "unknown";
#endif
}

static int zbus_proxy_ipc_rca_tx_max(struct zbus_proxy_agent_ipc_data *ipc_data)
{
	if (ipc_data == NULL || ipc_data->ipc_ept.instance == NULL) {
		return -ENOENT;
	}

	return ipc_service_get_tx_buffer_size(&ipc_data->ipc_ept);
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

	printk("APPCPU_POSTRX_%s endpoint=%s ret=%d channel=%s payload_len=%u bound_flag=%u uptime_ms=%u\n",
	       stage, ipc_data != NULL ? ipc_data->ept_cfg.name : "unknown", ret,
	       msg != NULL ? msg->channel_name : "unknown",
	       msg != NULL ? (unsigned int)msg->message_size : 0U,
	       zbus_proxy_ipc_rca_bound_flag(ipc_data), k_uptime_get_32());
}
#endif

static void zbus_proxy_ipc_rca_maybe_print_counters(struct zbus_proxy_agent_ipc_data *ipc_data,
						    const char *reason, int ret, size_t len)
{
	const uint32_t now = k_uptime_get_32();

	if ((now - zbus_proxy_ipc_rca_last_counter_ms) < ZBUS_PROXY_IPC_RCA_COUNTER_PERIOD_MS) {
		return;
	}

	zbus_proxy_ipc_rca_last_counter_ms = now;
	printk("PROD_ZBUS_IPC_COUNTERS role=%s endpoint=%s reason=%s sends=%d send_fail=%d recv_begin=%d recv_done=%d bound=%d unbound=%d errors=%d last_ret=%d last_len=%u bound_flag=%u tx_max=%d uptime_ms=%u\n",
	       zbus_proxy_ipc_rca_role(), ipc_data != NULL ? ipc_data->ept_cfg.name : "unknown",
	       reason != NULL ? reason : "periodic", (int)atomic_get(&zbus_proxy_ipc_rca_send_count),
	       (int)atomic_get(&zbus_proxy_ipc_rca_send_fail_count), (int)atomic_get(&zbus_proxy_ipc_rca_recv_begin_count),
	       (int)atomic_get(&zbus_proxy_ipc_rca_recv_done_count), (int)atomic_get(&zbus_proxy_ipc_rca_bound_count),
	       (int)atomic_get(&zbus_proxy_ipc_rca_unbound_count), (int)atomic_get(&zbus_proxy_ipc_rca_error_count), ret,
	       (unsigned int)len, zbus_proxy_ipc_rca_bound_flag(ipc_data), zbus_proxy_ipc_rca_tx_max(ipc_data), now);
}
#endif

static void zbus_proxy_agent_ipc_bound_cb(void *config)
{
	struct zbus_proxy_agent_ipc_data *ipc_data = (struct zbus_proxy_agent_ipc_data *)config;

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	ipc_data->bound = 1U;
#endif
	k_sem_give(&ipc_data->ept_bound_sem);
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	if (zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_bound_count)) {
		printk("PROD_ZBUS_IPC_EPT_BOUND role=%s endpoint=%s bound_flag=%u tx_max=%d uptime_ms=%u\n",
		       zbus_proxy_ipc_rca_role(), ipc_data->ept_cfg.name, zbus_proxy_ipc_rca_bound_flag(ipc_data),
		       zbus_proxy_ipc_rca_tx_max(ipc_data), k_uptime_get_32());
	}
#endif
	LOG_DBG("IPC endpoint %s bound", ipc_data->ept_cfg.name);
}

static void zbus_proxy_agent_ipc_unbound_cb(void *config)
{
	__maybe_unused struct zbus_proxy_agent_ipc_data *ipc_data = (struct zbus_proxy_agent_ipc_data *)config;

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	ipc_data->bound = 0U;
	if (zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_unbound_count)) {
		printk("PROD_ZBUS_IPC_EPT_UNBOUND role=%s endpoint=%s bound_flag=%u uptime_ms=%u\n",
		       zbus_proxy_ipc_rca_role(), ipc_data->ept_cfg.name, zbus_proxy_ipc_rca_bound_flag(ipc_data),
		       k_uptime_get_32());
	}
#endif
}

static void zbus_proxy_agent_ipc_error_cb(const char *error_msg, void *config)
{
	__maybe_unused struct zbus_proxy_agent_ipc_data *ipc_data =
		(struct zbus_proxy_agent_ipc_data *)config;

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	if (zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_error_count)) {
		printk("PROD_ZBUS_IPC_EPT_ERROR role=%s endpoint=%s error=%s uptime_ms=%u\n",
		       zbus_proxy_ipc_rca_role(), ipc_data != NULL ? ipc_data->ept_cfg.name : "unknown",
		       error_msg != NULL ? error_msg : "unknown", k_uptime_get_32());
	}
#endif
	LOG_ERR("IPC error: %s on endpoint %s", error_msg, ipc_data->ept_cfg.name);
}

static void zbus_proxy_agent_ipc_recv_callback(const void *data, size_t len, void *config)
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
		printk("PROD_ZBUS_IPC_RECV_BEGIN role=%s endpoint=%s len=%u channel=%s payload_len=%u bound_flag=%u uptime_ms=%u\n",
		       zbus_proxy_ipc_rca_role(), ipc_data->ept_cfg.name, (unsigned int)len, msg->channel_name,
		       (unsigned int)msg->message_size, zbus_proxy_ipc_rca_bound_flag(ipc_data), k_uptime_get_32());
	}
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_ROLE_APPCPU)
	zbus_proxy_ipc_rca_postrx_recv_marker("RECV_ENTER", ipc_data, msg, 0,
					      &zbus_proxy_ipc_rca_postrx_recv_enter_count);
#endif
#endif

	if (ipc_data->recv_cb) {
		ret = ipc_data->recv_cb(ipc_data->recv_cb_config_ptr, msg);
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
		const bool print_recv_done = zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_recv_done_count);
		if (print_recv_done) {
			printk("PROD_ZBUS_IPC_RECV_DONE role=%s endpoint=%s ret=%d channel=%s payload_len=%u bound_flag=%u uptime_ms=%u\n",
			       zbus_proxy_ipc_rca_role(), ipc_data->ept_cfg.name, ret, msg->channel_name,
			       (unsigned int)msg->message_size, zbus_proxy_ipc_rca_bound_flag(ipc_data), k_uptime_get_32());
		}
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_ROLE_APPCPU)
		zbus_proxy_ipc_rca_postrx_recv_marker("RECV_RETURN", ipc_data, msg, ret,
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
			printk("PROD_ZBUS_IPC_RECV_DONE role=%s endpoint=%s ret=%d channel=%s payload_len=%u bound_flag=%u uptime_ms=%u\n",
			       zbus_proxy_ipc_rca_role(), ipc_data->ept_cfg.name, -ENOSYS, msg->channel_name,
			       (unsigned int)msg->message_size, zbus_proxy_ipc_rca_bound_flag(ipc_data), k_uptime_get_32());
		}
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_ROLE_APPCPU)
		zbus_proxy_ipc_rca_postrx_recv_marker("RECV_RETURN", ipc_data, msg, -ENOSYS,
						      &zbus_proxy_ipc_rca_postrx_recv_return_count);
#endif
#endif
	}
}

static int zbus_proxy_agent_ipc_backend_init(const struct zbus_proxy_agent *agent)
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

	LOG_DBG("Initializing IPC backend for proxy agent");
	LOG_DBG("IPC config pointer: %p, device: %p", (void *)ipc_config, (void *)ipc_config->dev);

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
	ipc_data->ept_cfg.cb.received = zbus_proxy_agent_ipc_recv_callback;
	ipc_data->ept_cfg.cb.error = zbus_proxy_agent_ipc_error_cb;
	ipc_data->ept_cfg.cb.bound = zbus_proxy_agent_ipc_bound_cb;
	ipc_data->ept_cfg.cb.unbound = zbus_proxy_agent_ipc_unbound_cb;
	ipc_data->ept_cfg.priv = ipc_data;
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	ipc_data->bound = 0U;
#endif

	ret = ipc_service_open_instance(ipc_config->dev);
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	printk("PROD_ZBUS_IPC_EPT_OPEN role=%s device=%s endpoint=%s ret=%d uptime_ms=%u\n",
	       zbus_proxy_ipc_rca_role(), ipc_config->dev->name, ipc_config->ept_name, ret, k_uptime_get_32());
#endif
	if (ret < 0) {
		LOG_ERR("Failed to open IPC instance %s: %d", ipc_config->dev->name, ret);
		return ret;
	}

	ret = ipc_service_register_endpoint(ipc_config->dev, &ipc_data->ipc_ept,
					    &ipc_data->ept_cfg);
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	printk("PROD_ZBUS_IPC_EPT_REGISTER role=%s device=%s endpoint=%s ret=%d uptime_ms=%u\n",
	       zbus_proxy_ipc_rca_role(), ipc_config->dev->name, ipc_data->ept_cfg.name, ret, k_uptime_get_32());
#endif
	if (ret < 0) {
		LOG_ERR("Failed to register IPC endpoint %s: %d", ipc_data->ept_cfg.name, ret);
		ipc_service_close_instance(ipc_config->dev);

		return ret;
	}

	ret = k_sem_take(&ipc_data->ept_bound_sem,
			 K_MSEC(CONFIG_ZBUS_PROXY_AGENT_IPC_BIND_TIMEOUT_MS));
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	printk("PROD_ZBUS_IPC_EPT_BIND_WAIT role=%s endpoint=%s ret=%d bound_flag=%u tx_max=%d timeout_ms=%d uptime_ms=%u\n",
	       zbus_proxy_ipc_rca_role(), ipc_data->ept_cfg.name, ret, zbus_proxy_ipc_rca_bound_flag(ipc_data),
	       zbus_proxy_ipc_rca_tx_max(ipc_data), CONFIG_ZBUS_PROXY_AGENT_IPC_BIND_TIMEOUT_MS, k_uptime_get_32());
#endif
	if (ret < 0) {
		LOG_ERR("IPC endpoint %s failed to bind within %d ms: %d", ipc_data->ept_cfg.name,
			CONFIG_ZBUS_PROXY_AGENT_IPC_BIND_TIMEOUT_MS, ret);
		ipc_service_deregister_endpoint(&ipc_data->ipc_ept);
		ipc_service_close_instance(ipc_config->dev);

		return ret;
	}
	LOG_DBG("ZBUS Proxy agent IPC initialized for device %s with endpoint %s",
		ipc_config->dev->name, ipc_data->ept_cfg.name);
	ipc_data->initialized = 1U;

	return 0;
}

static int zbus_proxy_agent_ipc_backend_send(const struct zbus_proxy_agent *agent,
					     struct zbus_proxy_msg *msg)
{
	_ZBUS_ASSERT(agent != NULL, "Proxy agent config is NULL in IPC backend send");
	_ZBUS_ASSERT(msg != NULL, "Message is NULL in IPC backend send");

	int ret;
	const struct zbus_proxy_agent_ipc_config *ipc_config;
	struct zbus_proxy_agent_ipc_data *ipc_data;

	ipc_config = (const struct zbus_proxy_agent_ipc_config *)agent->backend_config;
	ipc_data = ipc_config->data;

	LOG_DBG("Sending message via IPC backend for proxy agent");

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	const bool print_send = zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_send_count);
	if (print_send) {
		printk("PROD_ZBUS_IPC_SEND role=%s endpoint=%s len=%u channel=%s payload_len=%u bound_flag=%u tx_max=%d uptime_ms=%u\n",
		       zbus_proxy_ipc_rca_role(), ipc_data->ept_cfg.name, (unsigned int)sizeof(struct zbus_proxy_msg),
		       msg->channel_name, (unsigned int)msg->message_size, zbus_proxy_ipc_rca_bound_flag(ipc_data),
		       zbus_proxy_ipc_rca_tx_max(ipc_data), k_uptime_get_32());
	}
#endif
	ret = ipc_service_send(&ipc_data->ipc_ept, msg, sizeof(struct zbus_proxy_msg));
	if (ret != sizeof(struct zbus_proxy_msg)) {
#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
		if (zbus_proxy_ipc_rca_first_n(&zbus_proxy_ipc_rca_send_fail_count)) {
			printk("PROD_ZBUS_IPC_SEND_RET role=%s endpoint=%s ret=%d len=%u channel=%s payload_len=%u bound_flag=%u tx_max=%d uptime_ms=%u\n",
			       zbus_proxy_ipc_rca_role(), ipc_data->ept_cfg.name, ret, (unsigned int)sizeof(struct zbus_proxy_msg),
			       msg->channel_name, (unsigned int)msg->message_size, zbus_proxy_ipc_rca_bound_flag(ipc_data),
			       zbus_proxy_ipc_rca_tx_max(ipc_data), k_uptime_get_32());
		}
		zbus_proxy_ipc_rca_maybe_print_counters(ipc_data, "send_fail", ret, sizeof(struct zbus_proxy_msg));
#endif
		LOG_ERR("Failed to send message via IPC endpoint %s: %d", ipc_data->ept_cfg.name,
			ret);
		return ret < 0 ? ret : -EIO;
	}

#if IS_ENABLED(CONFIG_UMWELT_ZBUS_PROXY_IPC_RCA_DIAG)
	if (print_send) {
		printk("PROD_ZBUS_IPC_SEND_RET role=%s endpoint=%s ret=%d len=%u channel=%s payload_len=%u bound_flag=%u tx_max=%d uptime_ms=%u\n",
		       zbus_proxy_ipc_rca_role(), ipc_data->ept_cfg.name, ret, (unsigned int)sizeof(struct zbus_proxy_msg),
		       msg->channel_name, (unsigned int)msg->message_size, zbus_proxy_ipc_rca_bound_flag(ipc_data),
		       zbus_proxy_ipc_rca_tx_max(ipc_data), k_uptime_get_32());
	}
	zbus_proxy_ipc_rca_maybe_print_counters(ipc_data, "send", ret, sizeof(struct zbus_proxy_msg));
#endif
	return 0;
}

static int zbus_proxy_agent_ipc_backend_set_recv_cb(const struct zbus_proxy_agent *agent,
						    zbus_proxy_agent_recv_cb_t recv_cb)
{
	_ZBUS_ASSERT(recv_cb != NULL, "Receive callback is NULL in set_recv_cb for IPC backend");
	_ZBUS_ASSERT(agent != NULL, "Proxy agent config is NULL in set_recv_cb for IPC backend");

	const struct zbus_proxy_agent_ipc_config *ipc_config;
	struct zbus_proxy_agent_ipc_data *ipc_data;

	ipc_config = (const struct zbus_proxy_agent_ipc_config *)agent->backend_config;
	ipc_data = ipc_config->data;

	LOG_DBG("Setting receive callback for IPC backend of proxy agent");

	ipc_data->recv_cb = recv_cb;
	ipc_data->recv_cb_config_ptr = agent;

	return 0;
}

const struct zbus_proxy_agent_backend_api zbus_proxy_agent_ipc_backend_api = {
	.backend_init = zbus_proxy_agent_ipc_backend_init,
	.backend_send = zbus_proxy_agent_ipc_backend_send,
	.backend_set_recv_cb = zbus_proxy_agent_ipc_backend_set_recv_cb,
};
