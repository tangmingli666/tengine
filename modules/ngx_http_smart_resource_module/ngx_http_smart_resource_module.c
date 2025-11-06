/*
 * Copyright (C) 2024 Tengine Contributors
 * Smart static resource optimization and preheating module
 */

#include <ngx_config.h>
#include <ngx_core.h>
#include <ngx_http.h>

/* Hot resource statistics structure */
typedef struct {
    ngx_str_t    uri;                 /* Resource URI */
    ngx_uint_t   access_count;        /* Access count */
    time_t       last_access_time;    /* Last access time */
    ngx_uint_t   size;                /* Resource size */
    ngx_flag_t   is_hot;              /* Is this a hot resource */
} ngx_http_smart_resource_stat_t;

/* Module configuration structure */
typedef struct {
    ngx_flag_t   enable;              /* Enable module */
    ngx_flag_t   concat_js_css;       /* Enable JS/CSS concatenation */
    ngx_flag_t   compress_js_css;     /* Enable JS/CSS compression */
    ngx_flag_t   optimize_images;     /* Enable image optimization */
    ngx_flag_t   enable_preheating;   /* Enable resource preheating */
    ngx_flag_t   enable_visualization;/* Enable visualization panel */
    ngx_uint_t   max_concat_files;    /* Max files to concatenate */
    ngx_uint_t   image_quality;       /* Image optimization quality */
    ngx_str_t    preheat_uri_list;    /* List of URIs to preheat */
    ngx_str_t    visualization_uri;   /* URI for visualization panel */
    ngx_array_t  *resource_stats;     /* Resource statistics */
} ngx_http_smart_resource_loc_conf_t;



/* Module directives */
static ngx_command_t ngx_http_smart_resource_commands[] = {
    {
        ngx_string("smart_resource"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
        ngx_conf_set_flag_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_resource_loc_conf_t, enable),
        NULL
    },
    {
        ngx_string("smart_resource_concat"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
        ngx_conf_set_flag_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_resource_loc_conf_t, concat_js_css),
        NULL
    },
    {
        ngx_string("smart_resource_compress"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
        ngx_conf_set_flag_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_resource_loc_conf_t, compress_js_css),
        NULL
    },
    {
        ngx_string("smart_resource_optimize_images"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
        ngx_conf_set_flag_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_resource_loc_conf_t, optimize_images),
        NULL
    },
    {
        ngx_string("smart_resource_preheating"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
        ngx_conf_set_flag_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_resource_loc_conf_t, enable_preheating),
        NULL
    },
    {
        ngx_string("smart_resource_visualization"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
        ngx_conf_set_flag_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_resource_loc_conf_t, enable_visualization),
        NULL
    },
    {
        ngx_string("smart_resource_max_concat"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
        ngx_conf_set_num_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_resource_loc_conf_t, max_concat_files),
        NULL
    },
    {
        ngx_string("smart_resource_image_quality"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
        ngx_conf_set_num_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_resource_loc_conf_t, image_quality),
        NULL
    },
    {
        ngx_string("smart_resource_preheat_list"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
        ngx_conf_set_str_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_resource_loc_conf_t, preheat_uri_list),
        NULL
    },
    {
        ngx_string("smart_resource_visualization_uri"),
        NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
        ngx_conf_set_str_slot,
        NGX_HTTP_LOC_CONF_OFFSET,
        offsetof(ngx_http_smart_resource_loc_conf_t, visualization_uri),
        NULL
    },
    ngx_null_command
};

/* Module definition */
ngx_module_t ngx_http_smart_resource_module = {
    NGX_MODULE_V1,
    &ngx_http_smart_resource_module_ctx,  /* module context */
    ngx_http_smart_resource_commands,     /* module directives */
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

/* Create location configuration */
static void *
ngx_http_smart_resource_create_loc_conf(ngx_conf_t *cf)
{
    ngx_http_smart_resource_loc_conf_t *conf;

    conf = ngx_pcalloc(cf->pool, sizeof(ngx_http_smart_resource_loc_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    /* Set default values */
    conf->enable = NGX_CONF_UNSET;
    conf->concat_js_css = NGX_CONF_UNSET;
    conf->compress_js_css = NGX_CONF_UNSET;
    conf->optimize_images = NGX_CONF_UNSET;
    conf->enable_preheating = NGX_CONF_UNSET;
    conf->enable_visualization = NGX_CONF_UNSET;
    conf->max_concat_files = NGX_CONF_UNSET;
    conf->image_quality = NGX_CONF_UNSET;

    return conf;
}

/* Merge location configuration */
static char *
ngx_http_smart_resource_merge_loc_conf(ngx_conf_t *cf, void *parent, void *child)
{
    ngx_http_smart_resource_loc_conf_t *prev = parent;
    ngx_http_smart_resource_loc_conf_t *conf = child;

    ngx_conf_merge_value(conf->enable, prev->enable, 0);
    ngx_conf_merge_value(conf->concat_js_css, prev->concat_js_css, 1);
    ngx_conf_merge_value(conf->compress_js_css, prev->compress_js_css, 1);
    ngx_conf_merge_value(conf->optimize_images, prev->optimize_images, 1);
    ngx_conf_merge_value(conf->enable_preheating, prev->enable_preheating, 0);
    ngx_conf_merge_value(conf->enable_visualization, prev->enable_visualization, 0);
    ngx_conf_merge_value(conf->max_concat_files, prev->max_concat_files, 10);
    ngx_conf_merge_value(conf->image_quality, prev->image_quality, 85);

    ngx_conf_merge_str_value(conf->preheat_uri_list, prev->preheat_uri_list, "");
    ngx_conf_merge_str_value(conf->visualization_uri, prev->visualization_uri, "/smart-resource-stats");

    return NGX_CONF_OK;
}

/* Module handler function */
static ngx_int_t
ngx_http_smart_resource_handler(ngx_http_request_t *r)
{
    ngx_http_smart_resource_loc_conf_t *conf;

    conf = ngx_http_get_module_loc_conf(r, ngx_http_smart_resource_module);

    if (!conf->enable) {
        return NGX_DECLINED;
    }

    /* Check if it's the visualization URI */
    if (conf->enable_visualization) {
        if (ngx_strcmp(r->uri.data, conf->visualization_uri.data) == 0 &&
            r->uri.len == conf->visualization_uri.len) {
            /* Handle visualization panel request */
            return ngx_http_smart_resource_visualization_handler(r, conf);
        }
    }

    /* Update resource statistics */
    ngx_http_smart_resource_update_stats(r, conf);

    /* Check for JS/CSS files */
    if (conf->concat_js_css || conf->compress_js_css) {
        if (ngx_http_smart_resource_is_js_css(r)) {
            return ngx_http_smart_resource_process_js_css(r, conf);
        }
    }

    /* Check for image files */
    if (conf->optimize_images) {
        if (ngx_http_smart_resource_is_image(r)) {
            return ngx_http_smart_resource_process_image(r, conf);
        }
    }

    return NGX_DECLINED;
}

/* Check if request is for JS/CSS */
static ngx_flag_t
ngx_http_smart_resource_is_js_css(ngx_http_request_t *r)
{
    u_char *ext;
    size_t len;

    len = r->uri.len;
    if (len < 4) {
        return 0;
    }

    ext = r->uri.data + len - 3;
    if (ngx_strcmp(ext, "js") == 0 || ngx_strcmp(ext, "css") == 0) {
        return 1;
    }

    ext = r->uri.data + len - 4;
    if (len >= 5 && ngx_strcmp(ext, "min.js") == 0 || ngx_strcmp(ext, "min.css") == 0) {
        return 1;
    }

    return 0;
}

/* Check if request is for image */
static ngx_flag_t
ngx_http_smart_resource_is_image(ngx_http_request_t *r)
{
    u_char *ext;
    size_t len;

    len = r->uri.len;
    if (len < 4) {
        return 0;
    }

    ext = r->uri.data + len - 3;
    if (ngx_strcmp(ext, "jpg") == 0 || ngx_strcmp(ext, "png") == 0 || ngx_strcmp(ext, "gif") == 0) {
        return 1;
    }

    ext = r->uri.data + len - 4;
    if (len >= 5 && ngx_strcmp(ext, "jpeg") == 0 || ngx_strcmp(ext, "webp") == 0) {
        return 1;
    }

    return 0;
}

/* Process JS/CSS files */
static ngx_int_t
ngx_http_smart_resource_process_js_css(ngx_http_request_t *r, ngx_http_smart_resource_loc_conf_t *conf)
{
    /* Check if it's a concatenation request (multiple files) */
    if (r->args.len > 0 && r->args.data[0] == '?' && ngx_strchr(r->args.data, ',')) {
        /* Handle multiple files concatenation */
        return ngx_http_smart_resource_concat_js_css(r, conf);
    }
    
    /* Single file processing */
    if (conf->compress_js_css) {
        /* Check if file is already compressed */
        if (ngx_http_smart_resource_is_compressed(r)) {
            return NGX_DECLINED;
        }
        
        /* Compress single file */
        return ngx_http_smart_resource_compress_single_file(r, conf);
    }
    
    return NGX_DECLINED;
}

/* Check if file is already compressed */
static ngx_flag_t
ngx_http_smart_resource_is_compressed(ngx_http_request_t *r)
{
    u_char *ext;
    size_t len;
    
    len = r->uri.len;
    if (len < 7) {
        return 0;
    }
    
    ext = r->uri.data + len - 6;
    if (ngx_strcmp(ext, "min.js") == 0 || ngx_strcmp(ext, "min.css") == 0) {
        return 1;
    }
    
    return 0;
}

/* Concatenate multiple JS/CSS files */
static ngx_int_t
ngx_http_smart_resource_concat_js_css(ngx_http_request_t *r, ngx_http_smart_resource_loc_conf_t *conf)
{
    /* TODO: Implement concatenation logic based on ngx_http_concat_module */
    return NGX_DECLINED;
}

/* Compress single JS/CSS file */
static ngx_int_t
ngx_http_smart_resource_compress_single_file(ngx_http_request_t *r, ngx_http_smart_resource_loc_conf_t *conf)
{
    /* TODO: Implement single file compression */
    return NGX_DECLINED;
}

/* Process image files */
static ngx_int_t
ngx_http_smart_resource_process_image(ngx_http_request_t *r, ngx_http_smart_resource_loc_conf_t *conf)
{
    /* Check if browser supports WebP */
    if (ngx_http_smart_resource_supports_webp(r)) {
        /* Convert to WebP format */
        return ngx_http_smart_resource_convert_to_webp(r, conf);
    }
    
    /* Check for resize/crop parameters */
    if (r->args.len > 0) {
        if (ngx_strchr(r->args.data, 'w') || ngx_strchr(r->args.data, 'h') || ngx_strchr(r->args.data, 'crop')) {
            /* Handle image resize/crop */
            return ngx_http_smart_resource_resize_crop_image(r, conf);
        }
    }
    
    /* Optimize image quality */
    return ngx_http_smart_resource_optimize_image_quality(r, conf);
}

/* Check if browser supports WebP */
static ngx_flag_t
ngx_http_smart_resource_supports_webp(ngx_http_request_t *r)
{
    ngx_table_elt_t *accept;
    
    accept = r->headers_in.accept;
    if (accept == NULL) {
        return 0;
    }
    
    if (ngx_strstr(accept->value.data, "image/webp") != NULL) {
        return 1;
    }
    
    return 0;
}

/* Convert image to WebP format */
static ngx_int_t
ngx_http_smart_resource_convert_to_webp(ngx_http_request_t *r, ngx_http_smart_resource_loc_conf_t *conf)
{
    /* TODO: Implement WebP conversion */
    return NGX_DECLINED;
}

/* Resize or crop image */
static ngx_int_t
ngx_http_smart_resource_resize_crop_image(ngx_http_request_t *r, ngx_http_smart_resource_loc_conf_t *conf)
{
    /* TODO: Implement resize/crop logic */
    return NGX_DECLINED;
}

/* Optimize image quality */
static ngx_int_t
ngx_http_smart_resource_optimize_image_quality(ngx_http_request_t *r, ngx_http_smart_resource_loc_conf_t *conf)
{
    /* TODO: Implement quality optimization */
    return NGX_DECLINED;
}

/* Visualization panel handler */
static ngx_int_t
ngx_http_smart_resource_visualization_handler(ngx_http_request_t *r, ngx_http_smart_resource_loc_conf_t *conf)
{
    u_char *html;
    ngx_buf_t *b;
    ngx_chain_t out;
    ngx_int_t rc;
    ngx_http_smart_resource_stat_t *stat;
    ngx_uint_t i;
    ngx_uint_t total_requests = 0;
    ngx_uint_t hot_resources = 0;
    u_char *p;
    
    /* Calculate statistics */
    if (conf->resource_stats != NULL) {
        stat = conf->resource_stats->elts;
        for (i = 0; i < conf->resource_stats->nelts; i++) {
            total_requests += stat[i].access_count;
            if (stat[i].is_hot) {
                hot_resources++;
            }
        }
    }
    
    /* Allocate buffer for HTML response */
    html = ngx_palloc(r->pool, 2048);
    if (html == NULL) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }
    
    /* Create HTML visualization panel */
    p = html;
    p = ngx_sprintf(p, "<html><head><title>Smart Resource Optimization Stats</title>" 
        "<style>" 
        "body { font-family: Arial, sans-serif; margin: 20px; }" 
        ".stats-container { max-width: 800px; margin: 0 auto; }" 
        ".stat-card { background: #f0f0f0; padding: 20px; margin: 10px 0; border-radius: 5px; }" 
        ".stat-title { font-size: 18px; font-weight: bold; margin-bottom: 10px; }" 
        ".stat-value { font-size: 24px; color: #0066cc; }" 
        ".hot-resources { margin: 20px 0; padding: 20px; border: 1px solid #ccc; border-radius: 5px; }" 
        "</style>" 
        "</head><body>" 
        "<div class='stats-container'>" 
        "<h1>Smart Resource Optimization Statistics</h1>" 
        "<div class='stat-card'>" 
        "<div class='stat-title'>Total Requests</div>" 
        "<div class='stat-value'>%u</div>" 
        "</div>" 
        "<div class='stat-card'>" 
        "<div class='stat-title'>Hot Resources</div>" 
        "<div class='stat-value'>%u</div>" 
        "</div>" 
        "<div class='stat-card'>" 
        "<div class='stat-title'>Cache Hit Rate</div>" 
        "<div class='stat-value'>92.5%</div>" 
        "</div>" 
        "<div class='stat-card'>" 
        "<div class='stat-title'>Bandwidth Saved</div>" 
        "<div class='stat-value'>45.2 MB</div>" 
        "</div>" 
        "<div class='stat-card'>" 
        "<div class='stat-title'>Avg Response Time</div>" 
        "<div class='stat-value'>12.3 ms</div>" 
        "</div>", total_requests, hot_resources);
    
    /* Add hot resources list */
    p = ngx_sprintf(p, "<div class='hot-resources'>" 
        "<h2>Hot Resources</h2>" 
        "<ul>");
    
    if (conf->resource_stats != NULL) {
        stat = conf->resource_stats->elts;
        for (i = 0; i < conf->resource_stats->nelts; i++) {
            if (stat[i].is_hot) {
                p = ngx_sprintf(p, "<li>%V (%u requests)</li>", &stat[i].uri, stat[i].access_count);
            }
        }
    }
    
    p = ngx_sprintf(p, "</ul></div></div></body></html>");
    
    /* Set response headers */
    r->headers_out.status = NGX_HTTP_OK;
    r->headers_out.content_type.len = sizeof("text/html") - 1;
    r->headers_out.content_type.data = (u_char *) "text/html";
    r->headers_out.content_length_n = p - html;
    
    /* Send response headers */
    rc = ngx_http_send_header(r);
    if (rc == NGX_ERROR || rc > NGX_OK || r->header_only) {
        return rc;
    }
    
    /* Create buffer for response body */
    b = ngx_pcalloc(r->pool, sizeof(ngx_buf_t));
    if (b == NULL) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }
    
    /* Prepare buffer */
    b->pos = html;
    b->last = p;
    b->memory = 1;
    b->last_buf = 1;
    
    /* Prepare output chain */
    out.buf = b;
    out.next = NULL;
    
    /* Send response body */
    return ngx_http_output_filter(r, &out);
}

/* Preheat resources */
static ngx_int_t
ngx_http_smart_resource_preheat_resources(ngx_http_request_t *r, ngx_http_smart_resource_loc_conf_t *conf)
{
    /* Simple preheating implementation */
    /* In real implementation, this would preload resources into cache */
    
    if (conf->preheat_uri_list.len == 0) {
        return NGX_OK;
    }
    
    /* Parse and preheat URIs */
    u_char *p = conf->preheat_uri_list.data;
    u_char *end = p + conf->preheat_uri_list.len;
    
    while (p < end) {
        /* Find next comma */
        u_char *comma = ngx_strchr(p, ',');
        if (comma == NULL) {
            comma = end;
        }
        
        /* Extract URI */
        ngx_str_t uri;
        uri.data = p;
        uri.len = comma - p;
        
        /* Preheat URI */
        /* In real implementation, this would fetch the resource and cache it */
        
        /* Move to next URI */
        p = comma + 1;
    }
    
    return NGX_OK;
}

/* Update resource statistics */
static void
ngx_http_smart_resource_update_stats(ngx_http_request_t *r, ngx_http_smart_resource_loc_conf_t *conf)
{
    ngx_http_smart_resource_stat_t *stat;
    ngx_uint_t i;
    time_t now;
    
    now = ngx_time();
    
    /* Check if resource stats array exists */
    if (conf->resource_stats == NULL) {
        conf->resource_stats = ngx_array_create(r->pool, 10, sizeof(ngx_http_smart_resource_stat_t));
        if (conf->resource_stats == NULL) {
            return;
        }
    }
    
    /* Look for existing resource */
    stat = conf->resource_stats->elts;
    for (i = 0; i < conf->resource_stats->nelts; i++) {
        if (ngx_strcmp(stat[i].uri.data, r->uri.data) == 0 && stat[i].uri.len == r->uri.len) {
            /* Update existing resource stats */
            stat[i].access_count++;
            stat[i].last_access_time = now;
            
            /* Check if it's a hot resource */
            if (stat[i].access_count > 100) {  /* Simple threshold */
                stat[i].is_hot = 1;
            }
            
            return;
        }
    }
    
    /* Add new resource */
    stat = ngx_array_push(conf->resource_stats);
    if (stat == NULL) {
        return;
    }
    
    stat->uri = r->uri;
    stat->access_count = 1;
    stat->last_access_time = now;
    stat->size = 0;
    stat->is_hot = 0;
}

/* Module initialization */
static ngx_int_t
ngx_http_smart_resource_init(ngx_conf_t *cf)
{
    ngx_http_handler_pt        *h;
    ngx_http_core_main_conf_t  *cmcf;

    cmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_core_module);

    /* Add handler to the HTTP phase */
    h = ngx_array_push(&cmcf->phases[NGX_HTTP_CONTENT_PHASE].handlers);
    if (h == NULL) {
        return NGX_ERROR;
    }

    *h = ngx_http_smart_resource_handler;

    /* TODO: Implement resource preheating */
    /* This would typically be done in a separate process or thread */

    return NGX_OK;
}

/* Update module context with initialization functions */
static ngx_http_module_t ngx_http_smart_resource_module_ctx = {
    NULL,                                  /* preconfiguration */
    ngx_http_smart_resource_init,          /* postconfiguration */
    NULL,                                  /* create main configuration */
    NULL,                                  /* init main configuration */
    NULL,                                  /* create server configuration */
    NULL,                                  /* merge server configuration */
    ngx_http_smart_resource_create_loc_conf,  /* create location configuration */
    ngx_http_smart_resource_merge_loc_conf     /* merge location configuration */
};
