/*
 * Copyright (C) Tengine Contributors
 * Smart Traffic Cleaning and Edge Protection Module
 */

#include <ngx_config.h>
#include <ngx_core.h>
#include <ngx_http.h>

/* Module constants */
#define NGX_HTTP_SMART_DEFENSE_VERSION "1.0"
#define NGX_HTTP_SMART_DEFENSE_ZONE_SIZE 10M
#define NGX_HTTP_SMART_DEFENSE_DEFAULT_RATE 100 /* requests per second */
#define NGX_HTTP_SMART_DEFENSE_DEFAULT_BURST 50

/* Connection state flags */
#define NGX_HTTP_SMART_DEFENSE_FLAG_ATTACKER 0x01
#define NGX_HTTP_SMART_DEFENSE_FLAG_BANNED 0x02
#define NGX_HTTP_SMART_DEFENSE_FLAG_WHITELIST 0x04

/* Attack types */
typedef enum {
    NGX_HTTP_SMART_DEFENSE_ATTACK_NONE = 0,
    NGX_HTTP_SMART_DEFENSE_ATTACK_DDOS,
    NGX_HTTP_SMART_DEFENSE_ATTACK_CRAWLER,
    NGX_HTTP_SMART_DEFENSE_ATTACK_MALICIOUS
} ngx_http_smart_defense_attack_type_t;

/* Per-IP statistics */
typedef struct {
    u_char                       color;
    u_char                       dummy;
    u_short                      len;
    ngx_queue_t                  queue;
    ngx_msec_t                   last_access;
    ngx_uint_t                   request_count;
    ngx_uint_t                   attack_score;
    ngx_uint_t                   flags;
    ngx_http_smart_defense_attack_type_t last_attack;
    u_char                       data[1]; /* IP address storage */
} ngx_http_smart_defense_node_t;

/* Shared memory context */
typedef struct {
    ngx_rbtree_t                  rbtree;
    ngx_rbtree_node_t             sentinel;
    ngx_queue_t                   queue;
    ngx_uint_t                   total_connections;
    ngx_uint_t                   attack_connections;
} ngx_http_smart_defense_shctx_t;

/* Per-request context */
typedef struct {
    ngx_http_smart_defense_shctx_t  *sh;
    ngx_slab_pool_t             *shpool;
    ngx_http_complex_value_t     key;
    ngx_uint_t                   rate;
    ngx_uint_t                   burst;
    ngx_uint_t                   detect_window;
    ngx_uint_t                   ban_duration;
} ngx_http_smart_defense_ctx_t;

/* Configuration for a defense zone */
typedef struct {
    ngx_shm_zone_t              *shm_zone;
    ngx_uint_t                   rate;
    ngx_uint_t                   burst;
    ngx_uint_t                   detect_window;
    ngx_uint_t                   ban_duration;
    ngx_uint_t                   attack_threshold;
} ngx_http_smart_defense_zone_t;

/* Module configuration */
typedef struct {
    ngx_array_t                  zones;
    ngx_uint_t                   log_level;
    ngx_uint_t                   status_code;
    ngx_flag_t                   enable;
    ngx_flag_t                   enable_crawler_detect;
    ngx_flag_t                   enable_ddos_detect;
    ngx_str_t                    whitelist;
    ngx_str_t                    blacklist;
} ngx_http_smart_defense_conf_t;

/* Forward declarations */
static ngx_int_t ngx_http_smart_defense_handler(ngx_http_request_t *r);
static ngx_int_t ngx_http_smart_defense_postconfiguration(ngx_conf_t *cf);
static void *ngx_http_smart_defense_create_main_conf(ngx_conf_t *cf);
static void *ngx_http_smart_defense_create_loc_conf(ngx_conf_t *cf);
static char *ngx_http_smart_defense_merge_loc_conf(ngx_conf_t *cf, void *parent, void *child);
static char *ngx_http_smart_defense_zone(ngx_conf_t *cf, ngx_command_t *cmd, void *conf);
static char *ngx_http_smart_defense_enable(ngx_conf_t *cf, ngx_command_t *cmd, void *conf);
static ngx_int_t ngx_http_smart_defense_init(ngx_conf_t *cf);
static ngx_int_t ngx_http_smart_defense_add_variables(ngx_conf_t *cf);
static void ngx_http_smart_defense_expire(ngx_http_smart_defense_ctx_t *ctx);
static ngx_int_t ngx_http_smart_defense_detect_attack(ngx_http_request_t *r, ngx_http_smart_defense_node_t *node);
static ngx_int_t ngx_http_smart_defense_rbtree_insert(ngx_http_smart_defense_ctx_t *ctx, ngx_uint_t hash, ngx_str_t *key, ngx_http_smart_defense_node_t **node);
static ngx_http_smart_defense_node_t *ngx_http_smart_defense_rbtree_lookup(ngx_http_smart_defense_ctx_t *ctx, ngx_uint_t hash, ngx_str_t *key);

/* Module commands */
static ngx_command_t ngx_http_smart_defense_commands[] = {
    {
        ngx_string("smart_defense_zone"),
        NGX_HTTP_MAIN_CONF|NGX_CONF_TAKE4,
        ngx_http_smart_defense_zone,
        0,
        0,
        NULL
    },
    {
        ngx_string("smart_defense_enable"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
        ngx_conf_set_flag_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_defense_conf_t, enable),
        NULL
    },
    {
        ngx_string("smart_defense_crawler_detect"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
        ngx_conf_set_flag_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_defense_conf_t, enable_crawler_detect),
        NULL
    },
    {
        ngx_string("smart_defense_ddos_detect"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
        ngx_conf_set_flag_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_defense_conf_t, enable_ddos_detect),
        NULL
    },
    {
        ngx_string("smart_defense_status_code"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
        ngx_conf_set_num_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_defense_conf_t, status_code),
        NULL
    },
    {
        ngx_string("smart_defense_log_level"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
        ngx_conf_set_enum_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_defense_conf_t, log_level),
        NULL
    },
    {
        ngx_string("smart_defense_whitelist"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
        ngx_conf_set_str_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_defense_conf_t, whitelist),
        NULL
    },
    {
        ngx_string("smart_defense_blacklist"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
        ngx_conf_set_str_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_defense_conf_t, blacklist),
        NULL
    },
    ngx_null_command
};

/* Module context */
static ngx_http_module_t ngx_http_smart_defense_module_ctx = {
    ngx_http_smart_defense_add_variables,  /* preconfiguration */
    ngx_http_smart_defense_postconfiguration, /* postconfiguration */
    ngx_http_smart_defense_create_main_conf, /* create main configuration */
    NULL,                                  /* init main configuration */
    NULL,                                  /* create server configuration */
    NULL,                                  /* merge server configuration */
    ngx_http_smart_defense_create_loc_conf, /* create location configuration */
    ngx_http_smart_defense_merge_loc_conf   /* merge location configuration */
};

/* Module definition */
ngx_module_t ngx_http_smart_defense_module = {
    NGX_MODULE_V1,
    &ngx_http_smart_defense_module_ctx,   /* module context */
    ngx_http_smart_defense_commands,       /* module directives */
    NGX_HTTP_MODULE,                       /* module type */
    NULL,                                  /* init master */
    NULL,                                  /* init module */
    NULL,                                  /* init process */
    NULL,                                  /* init thread */
    NULL,                                  /* exit thread */
    NULL,                                  /* exit process */
    NULL,                                  /* exit master */
    NGX_MODULE_V1_PADDING
};

/* Variable definitions */
static ngx_http_variable_t ngx_http_smart_defense_variables[] = {
    {
        ngx_string("smart_defense_status"),
        NULL,
        NULL,
        0,
        0,
        0
    },
    {
        ngx_string("smart_defense_attack_type"),
        NULL,
        NULL,
        0,
        0,
        0
    },
    {
        ngx_string("smart_defense_version"),
        NULL,
        NULL,
        NGX_HTTP_VAR_NOCACHEABLE,
        0,
        0
    },
    ngx_null_variable
};

/* Create main configuration */
static void *ngx_http_smart_defense_create_main_conf(ngx_conf_t *cf) {
    ngx_http_smart_defense_conf_t *conf;

    conf = ngx_pcalloc(cf->pool, sizeof(ngx_http_smart_defense_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    ngx_array_init(&conf->zones, cf->pool, 4, sizeof(ngx_http_smart_defense_zone_t));
    conf->enable = NGX_CONF_UNSET;
    conf->enable_crawler_detect = NGX_CONF_UNSET;
    conf->enable_ddos_detect = NGX_CONF_UNSET;
    conf->status_code = NGX_CONF_UNSET;
    conf->log_level = NGX_CONF_UNSET;

    return conf;
}

/* Create location configuration */
static void *ngx_http_smart_defense_create_loc_conf(ngx_conf_t *cf) {
    ngx_http_smart_defense_conf_t *conf;

    conf = ngx_pcalloc(cf->pool, sizeof(ngx_http_smart_defense_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    conf->enable = NGX_CONF_UNSET;
    conf->enable_crawler_detect = NGX_CONF_UNSET;
    conf->enable_ddos_detect = NGX_CONF_UNSET;
    conf->status_code = NGX_CONF_UNSET;
    conf->log_level = NGX_CONF_UNSET;

    return conf;
}

/* Merge location configuration */
static char *ngx_http_smart_defense_merge_loc_conf(ngx_conf_t *cf, void *parent, void *child) {
    ngx_http_smart_defense_conf_t *prev = parent;
    ngx_http_smart_defense_conf_t *conf = child;

    ngx_conf_merge_value(conf->enable, prev->enable, 0);
    ngx_conf_merge_value(conf->enable_crawler_detect, prev->enable_crawler_detect, 1);
    ngx_conf_merge_value(conf->enable_ddos_detect, prev->enable_ddos_detect, 1);
    ngx_conf_merge_value(conf->status_code, prev->status_code, 403);
    ngx_conf_merge_value(conf->log_level, prev->log_level, NGX_LOG_WARN);

    return NGX_CONF_OK;
}

/* Add custom variables */
static ngx_int_t ngx_http_smart_defense_add_variables(ngx_conf_t *cf) {
    ngx_http_variable_t *var, *v;

    for (v = ngx_http_smart_defense_variables; v->name.len; v++) {
        var = ngx_http_add_variable(cf, &v->name, v->flags);
        if (var == NULL) {
            return NGX_ERROR;
        }
        var->get_handler = v->get_handler;
        var->data = v->data;
    }

    return NGX_OK;
}

/* Zone creation command handler */
static char *ngx_http_smart_defense_zone(ngx_conf_t *cf, ngx_command_t *cmd, void *conf) {
    ngx_http_smart_defense_conf_t *sdcf = conf;
    ngx_http_smart_defense_zone_t *zone;
    ngx_str_t *value, name, key, size;
    ngx_shm_zone_t *shm_zone;

    value = cf->args->elts;
    name = value[1];
    key = value[2];
    size = value[3];

    /* Allocate zone structure */
    zone = ngx_array_push(&sdcf->zones);
    if (zone == NULL) {
        return NGX_CONF_ERROR;
    }

    ngx_memzero(zone, sizeof(ngx_http_smart_defense_zone_t));

    /* Create shared memory zone */
    shm_zone = ngx_shared_memory_add(cf, &name, &size, &ngx_http_smart_defense_module);
    if (shm_zone == NULL) {
        return NGX_CONF_ERROR;
    }

    zone->shm_zone = shm_zone;
    zone->rate = NGX_HTTP_SMART_DEFENSE_DEFAULT_RATE;
    zone->burst = NGX_HTTP_SMART_DEFENSE_DEFAULT_BURST;
    zone->detect_window = 60000; /* 60 seconds */
    zone->ban_duration = 300000; /* 5 minutes */
    zone->attack_threshold = 100;

    shm_zone->data = zone;

    return NGX_CONF_OK;
}

/* Postconfiguration */
static ngx_int_t ngx_http_smart_defense_postconfiguration(ngx_conf_t *cf) {
    ngx_http_handler_pt        *h;
    ngx_http_core_main_conf_t  *cmcf;

    cmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_core_module);

    /* Add the handler to the HTTP request processing phase */
    h = ngx_array_push(&cmcf->phases[NGX_HTTP_ACCESS_PHASE].handlers);
    if (h == NULL) {
        return NGX_ERROR;
    }

    *h = ngx_http_smart_defense_handler;

    return NGX_OK;
}

/* RBTREE lookup */
static ngx_http_smart_defense_node_t *ngx_http_smart_defense_rbtree_lookup(ngx_http_smart_defense_ctx_t *ctx, ngx_uint_t hash, ngx_str_t *key) {
    ngx_rbtree_node_t *node, *sentinel;

    node = ctx->sh->rbtree.root;
    sentinel = ctx->sh->rbtree.sentinel;

    while (node != sentinel) {
        if (hash < node->key) {
            node = node->left;
            continue;
        }

        if (hash > node->key) {
            node = node->right;
            continue;
        }

        /* hash == node->key */
        return (ngx_http_smart_defense_node_t *) node;
    }

    return NULL;
}

/* RBTREE insertion */
static ngx_int_t ngx_http_smart_defense_rbtree_insert(ngx_http_smart_defense_ctx_t *ctx, ngx_uint_t hash, ngx_str_t *key, ngx_http_smart_defense_node_t **node) {
    ngx_rbtree_node_t **p, *temp, *sentinel;
    size_t len;

    p = &ctx->sh->rbtree.root;
    temp = NULL;
    sentinel = ctx->sh->rbtree.sentinel;

    while (*p != sentinel) {
        temp = *p;

        if (hash < temp->key) {
            p = &temp->left;
            continue;
        }

        if (hash > temp->key) {
            p = &temp->right;
            continue;
        }

        /* hash == temp->key */
        *node = (ngx_http_smart_defense_node_t *) temp;
        return NGX_OK;
    }

    /* Allocate new node */
    len = offsetof(ngx_http_smart_defense_node_t, data) + key->len;
    *node = ngx_slab_alloc_locked(ctx->shpool, len);
    if (*node == NULL) {
        return NGX_ERROR;
    }

    ngx_memzero(*node, len);
    (*node)->len = key->len;
    ngx_memcpy((*node)->data, key->data, key->len);
    (*node)->last_access = ngx_current_msec;
    (*node)->request_count = 1;

    /* Insert into RBTREE */
    ngx_rbtree_insert(&ctx->sh->rbtree, (ngx_rbtree_node_t *) *node);
    ngx_queue_insert_head(&ctx->sh->queue, &(*node)->queue);

    return NGX_OK;
}

/* Attack detection logic */
static ngx_int_t ngx_http_smart_defense_detect_attack(ngx_http_request_t *r, ngx_http_smart_defense_node_t *node) {
    ngx_http_smart_defense_conf_t *conf;
    ngx_uint_t elapsed;
    ngx_http_headers_in_t *headers;
    ngx_table_elt_t *ua;

    conf = ngx_http_get_module_loc_conf(r, ngx_http_smart_defense_module);
    headers = &r->headers_in;

    /* Check request frequency for DDoS */
    if (conf->enable_ddos_detect) {
        elapsed = ngx_current_msec - node->last_access;
        if (elapsed < 10) { /* Less than 10ms between requests */
            node->attack_score += 10;
        } else if (elapsed < 100) {
            node->attack_score += 5;
        }
    }

    /* Check User-Agent for crawlers */
    if (conf->enable_crawler_detect) {
        ua = headers->user_agent;
        if (ua != NULL) {
            /* Simple crawler detection */
            if (ngx_strstr(ua->value.data, (u_char *) "bot") != NULL ||
                ngx_strstr(ua->value.data, (u_char *) "crawler") != NULL ||
                ngx_strstr(ua->value.data, (u_char *) "spider") != NULL ||
                ngx_strstr(ua->value.data, (u_char *) "scraper") != NULL) {
                node->attack_score += 20;
                return NGX_HTTP_SMART_DEFENSE_ATTACK_CRAWLER;
            }
        }
    }

    /* Determine attack type based on score */
    if (node->attack_score > conf->attack_threshold) {
        if (node->attack_score > conf->attack_threshold * 2) {
            return NGX_HTTP_SMART_DEFENSE_ATTACK_DDOS;
        } else {
            return NGX_HTTP_SMART_DEFENSE_ATTACK_MALICIOUS;
        }
    }

    return NGX_HTTP_SMART_DEFENSE_ATTACK_NONE;
}

/* Expire old entries */
static void ngx_http_smart_defense_expire(ngx_http_smart_defense_ctx_t *ctx) {
    ngx_http_smart_defense_node_t *node;
    ngx_queue_t *q;
    ngx_msec_t now;

    now = ngx_current_msec;

    /* Remove expired entries from queue and rbtree */
    q = ngx_queue_last(&ctx->sh->queue);
    while (q != ngx_queue_sentinel(&ctx->sh->queue)) {
        node = ngx_queue_data(q, ngx_http_smart_defense_node_t, queue);
        q = ngx_queue_prev(q);

        /* Expire entries older than 1 hour */
        if (now - node->last_access > 3600000) {
            ngx_queue_remove(&node->queue);
            ngx_rbtree_delete(&ctx->sh->rbtree, (ngx_rbtree_node_t *) node);
            ngx_slab_free_locked(ctx->shpool, node);
        } else {
            break;
        }
    }
}

/* Main request handler */
static ngx_int_t ngx_http_smart_defense_handler(ngx_http_request_t *r) {
    ngx_http_smart_defense_conf_t *conf;
    ngx_http_smart_defense_zone_t *zone;
    ngx_http_smart_defense_ctx_t ctx;
    ngx_http_smart_defense_node_t *node;
    ngx_int_t rc, attack_type;
    ngx_uint_t i, hash;
    ngx_str_t key;
    ngx_msec_t now;

    conf = ngx_http_get_module_loc_conf(r, ngx_http_smart_defense_module);

    if (!conf->enable) {
        return NGX_DECLINED;
    }

    /* Get client IP address */
    key = r->connection->addr_text;
    hash = ngx_crc32_short(key.data, key.len);
    now = ngx_current_msec;

    /* Process each configured zone */
    zone = conf->zones.elts;
    for (i = 0; i < conf->zones.nelts; i++) {
        ctx.sh = zone[i].shm_zone->shm.addr;
        ctx.shpool = zone[i].shm_zone->shm.slab;
        ctx.rate = zone[i].rate;
        ctx.burst = zone[i].burst;
        ctx.detect_window = zone[i].detect_window;
        ctx.ban_duration = zone[i].ban_duration;

        /* Expire old entries */
        ngx_http_smart_defense_expire(&ctx);

        /* Lookup or insert IP in shared memory */
        rc = ngx_http_smart_defense_rbtree_insert(&ctx, hash, &key, &node);
        if (rc != NGX_OK) {
            continue;
        }

        /* Check if IP is banned */
        if (node->flags & NGX_HTTP_SMART_DEFENSE_FLAG_BANNED) {
            if (now - node->last_access < ctx.ban_duration) {
                ngx_log_error(conf->log_level, r->connection->log, 0,
                    "smart_defense: IP %V is banned", &key);
                return ngx_http_send_error(r, conf->status_code, NULL);
            } else {
                /* Remove ban */
                node->flags &= ~NGX_HTTP_SMART_DEFENSE_FLAG_BANNED;
                node->attack_score = 0;
            }
        }

        /* Check whitelist */
        if (!(node->flags & NGX_HTTP_SMART_DEFENSE_FLAG_WHITELIST)) {
            /* Detect attack */
            attack_type = ngx_http_smart_defense_detect_attack(r, node);
            node->last_attack = attack_type;

            if (attack_type != NGX_HTTP_SMART_DEFENSE_ATTACK_NONE) {
                node->attack_score++;

                /* Ban if attack score is too high */
                if (node->attack_score > zone[i].attack_threshold * 3) {
                    node->flags |= NGX_HTTP_SMART_DEFENSE_FLAG_BANNED;
                    ngx_log_error(conf->log_level, r->connection->log, 0,
                        "smart_defense: IP %V banned for attack type %d",
                        &key, attack_type);
                    return ngx_http_send_error(r, conf->status_code, NULL);
                }

                /* Log attack */
                ngx_log_error(conf->log_level, r->connection->log, 0,
                    "smart_defense: IP %V detected attack type %d, score %u",
                    &key, attack_type, node->attack_score);
            } else {
                /* Reduce attack score for good behavior */
                if (node->attack_score > 0) {
                    node->attack_score--;
                }
            }
        }

        /* Update statistics */
        node->last_access = now;
        node->request_count++;
        ctx.sh->total_connections++;
    }

    return NGX_DECLINED;
}

/* Module initialization */
static ngx_int_t ngx_http_smart_defense_init(ngx_conf_t *cf) {
    /* TODO: Implement module initialization */
    return NGX_OK;
}
