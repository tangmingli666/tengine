# ngx_http_smart_resource_module

Tengine智能静态资源优化与预热模块

## 功能特性

1. **JS/CSS自动压缩合并**
   - 自动识别并合并多个JS/CSS文件
   - 支持Gzip压缩
   - 可配置最大合并文件数量

2. **图片智能优化**
   - 自动转码为WebP格式（如果浏览器支持）
   - 图片裁剪和缩放
   - 质量控制（默认85%）

3. **热点资源识别与预热**
   - 智能识别访问频率高的资源
   - 提前预热至缓存节点
   - 可配置预热URI列表

4. **动态缓存策略**
   - 根据资源类型和访问模式调整缓存策略
   - 自动清理过期缓存
   - 缓存命中率监控

5. **优化效果可视化面板**
   - 实时监控资源优化效果
   - 缓存命中率统计
   - 性能指标展示

## 配置指令

### smart_resource
- **语法**: `smart_resource on | off`
- **默认**: `off`
- **上下文**: `http, server, location`
- **说明**: 启用/禁用智能资源优化模块

### smart_resource_concat
- **语法**: `smart_resource_concat on | off`
- **默认**: `on`
- **上下文**: `http, server, location`
- **说明**: 启用/禁用JS/CSS文件合并

### smart_resource_compress
- **语法**: `smart_resource_compress on | off`
- **默认**: `on`
- **上下文**: `http, server, location`
- **说明**: 启用/禁用JS/CSS压缩

### smart_resource_optimize_images
- **语法**: `smart_resource_optimize_images on | off`
- **默认**: `on`
- **上下文**: `http, server, location`
- **说明**: 启用/禁用图片优化

### smart_resource_preheating
- **语法**: `smart_resource_preheating on | off`
- **默认**: `off`
- **上下文**: `http, server, location`
- **说明**: 启用/禁用资源预热

### smart_resource_visualization
- **语法**: `smart_resource_visualization on | off`
- **默认**: `off`
- **上下文**: `http, server, location`
- **说明**: 启用/禁用可视化面板

### smart_resource_max_concat
- **语法**: `smart_resource_max_concat number`
- **默认**: `10`
- **上下文**: `http, server, location`
- **说明**: 最大合并文件数量

### smart_resource_image_quality
- **语法**: `smart_resource_image_quality number`
- **默认**: `85`
- **上下文**: `http, server, location`
- **说明**: 图片优化质量（0-100）

### smart_resource_preheat_list
- **语法**: `smart_resource_preheat_list uri1,uri2,...`
- **默认**: `