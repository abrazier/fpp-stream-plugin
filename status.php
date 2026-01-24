<?php
// FPP Stream Plugin - Main Page

// Fetch current status from the plugin API
$possibleUrls = [
    "http://127.0.0.1/api/plugin-apis/fpp-stream-status",
    "http://127.0.0.1/fpp-stream-status",
];

$status = [];
$usedUrl = "";

foreach ($possibleUrls as $url) {
    $ch = curl_init($url);
    curl_setopt($ch, CURLOPT_RETURNTRANSFER, true);
    curl_setopt($ch, CURLOPT_TIMEOUT, 2);
    $response = curl_exec($ch);
    $httpCode = curl_getinfo($ch, CURLINFO_HTTP_CODE);
    curl_close($ch);

    if ($httpCode == 200 && $response) {
        $status = json_decode($response, true);
        $usedUrl = $url;
        break;
    }
}

$config = $status['config'] ?? [];
$metrics = $status['metrics'] ?? [];
$queues = $status['queues'] ?? [];

// Fetch timing data
$timing = [];
if (!empty($usedUrl)) {
    $timingUrl = str_replace('fpp-stream-status', 'fpp-stream-timing', $usedUrl);
    $ch = curl_init($timingUrl);
    curl_setopt($ch, CURLOPT_RETURNTRANSFER, true);
    curl_setopt($ch, CURLOPT_TIMEOUT, 2);
    $timingResponse = curl_exec($ch);
    curl_close($ch);
    $timing = json_decode($timingResponse, true) ?? [];
}

// Calculate queue totals
$syncQueue = $queues['files_to_sync'] ?? 0;
$monitorQueue = $queues['files_to_monitor'] ?? 0;
$removeQueue = $queues['files_to_remove'] ?? 0;
$deleteQueue = $queues['files_to_delete'] ?? 0;
$totalQueued = $syncQueue + $monitorQueue + $removeQueue + $deleteQueue;
?>

<div class="container-fluid" id="fpp-stream-status-page">
    <div class="d-flex justify-content-between align-items-center mb-2">
        <div>
            <h2 class="mb-0">FPP Stream Plugin</h2>
            <small class="text-muted">v1.0 &middot; Synchronized audio streaming for your light show</small>
        </div>
        <div>
            <label style="cursor: pointer; font-size: 0.8em;" class="text-muted">
                <input type="checkbox" id="autoRefresh" style="margin-right: 4px; vertical-align: middle;">
                Auto-refresh
            </label>
            <span class="text-muted" style="font-size: 0.75em; margin-left: 6px;" id="lastRefresh"></span>
        </div>
    </div>

    <?php if (empty($status)): ?>
        <div class="alert alert-warning">
            <strong>Plugin not responding.</strong> Make sure FPPD is running and the plugin loaded successfully.
            Check <em>Status &rarr; FPPD Log</em> for errors.
        </div>
    <?php else: ?>

    <!-- Status Summary -->
    <div class="card mb-3">
        <div class="card-body py-2">
            <div class="d-flex flex-wrap align-items-center gap-3" style="gap: 1rem;">
                <div>
                    <strong class="small">Backend:</strong>
                    <?php if (!empty($config['backend_registered']) && $config['backend_registered']): ?>
                        <span class="badge bg-success">Connected</span>
                        <span class="small text-muted"><?= htmlspecialchars($config['backend_url'] ?? '') ?></span>
                    <?php else: ?>
                        <span class="badge bg-warning text-dark">Waiting</span>
                    <?php endif; ?>
                </div>
                <div>
                    <strong class="small">Files:</strong>
                    <span class="small"><?= htmlspecialchars($metrics['files_being_monitored'] ?? '0') ?> monitored</span>
                </div>
                <div>
                    <strong class="small">Now Playing:</strong>
                    <?php if (!empty($timing['current_song'])): ?>
                        <span class="small"><?= htmlspecialchars($timing['current_song']) ?></span>
                        <span class="text-muted small">(<?= htmlspecialchars($timing['time_elapsed'] ?? '0:00') ?> / <?= htmlspecialchars($timing['time_remaining'] ?? '0:00') ?>)</span>
                    <?php else: ?>
                        <span class="small text-muted">None</span>
                    <?php endif; ?>
                </div>
            </div>
        </div>
    </div>

    <!-- File Sync & Actions -->
    <div class="card mb-3">
        <div class="card-header py-2"><h6 class="mb-0">File Sync</h6></div>
        <div class="card-body py-2">
            <div class="d-flex flex-wrap justify-content-between align-items-start">
                <div>
                    <?php if (!empty($metrics)): ?>
                    <table class="table table-sm mb-0 small" style="width: auto;">
                        <tr>
                            <th class="border-0 ps-0">Syncs:</th>
                            <td class="border-0">
                                <span class="text-success"><?= htmlspecialchars($metrics['sync_success_count'] ?? '0') ?> succeeded</span>
                                <?php if (($metrics['sync_fail_count'] ?? 0) > 0): ?>
                                    / <span class="text-danger"><?= htmlspecialchars($metrics['sync_fail_count']) ?> failed</span>
                                <?php endif; ?>
                            </td>
                        </tr>
                        <tr>
                            <th class="ps-0">Events:</th>
                            <td><?= htmlspecialchars($metrics['file_created_events'] ?? '0') ?> created, <?= htmlspecialchars($metrics['file_deleted_events'] ?? '0') ?> deleted</td>
                        </tr>
                        <?php if ($totalQueued > 0): ?>
                        <tr>
                            <th class="ps-0">Queued:</th>
                            <td>
                                <?php if ($syncQueue > 0): ?>Sync: <?= $syncQueue ?> <?php endif; ?>
                                <?php if ($monitorQueue > 0): ?>Monitor: <?= $monitorQueue ?> <?php endif; ?>
                                <?php if ($removeQueue > 0): ?>Remove: <?= $removeQueue ?> <?php endif; ?>
                                <?php if ($deleteQueue > 0): ?>Delete: <?= $deleteQueue ?> <?php endif; ?>
                            </td>
                        </tr>
                        <?php endif; ?>
                    </table>
                    <?php endif; ?>
                </div>
                <div class="text-end">
                    <button class="btn btn-primary btn-sm" id="btnScanNow" onclick="triggerScan()">Scan Music Directory</button>
                    <br>
                    <span id="scanResult" class="small"></span>
                </div>
            </div>
        </div>
    </div>

    <?php endif; ?>

    <!-- Developer Settings -->
    <details class="mb-3">
        <summary class="small text-muted" style="cursor: pointer;"><strong>Developer Settings</strong> &mdash; Environment variable configuration reference</summary>
        <div class="card mt-2">
            <div class="card-body py-2">
                <p class="small text-muted mb-2">
                    Configure in <code>/home/fpp/media/config/plugin.fpp-stream-plugin</code>. Restart FPPD after changes.
                </p>
                <table class="table table-sm table-hover small mb-0">
                    <thead>
                        <tr>
                            <th>Setting</th>
                            <th>Variable</th>
                            <th>Default</th>
                            <th>Active</th>
                        </tr>
                    </thead>
                    <tbody>
                        <tr>
                            <td>File Sync Interval</td>
                            <td><code>FPP_STREAM_FILE_SYNC_INTERVAL_MS</code></td>
                            <td>5000 ms</td>
                            <td><?= !empty($config['file_sync_interval_ms']) ? htmlspecialchars($config['file_sync_interval_ms']) . ' ms' : '<span class="text-muted">-</span>' ?></td>
                        </tr>
                        <tr>
                            <td>Media Sync Throttle</td>
                            <td><code>FPP_STREAM_MEDIA_SYNC_THROTTLE_MS</code></td>
                            <td>250 ms</td>
                            <td><?= !empty($config['media_sync_throttle_ms']) ? htmlspecialchars($config['media_sync_throttle_ms']) . ' ms' : '<span class="text-muted">-</span>' ?></td>
                        </tr>
                        <tr>
                            <td>Deferred Monitor Interval</td>
                            <td><code>FPP_STREAM_DEFERRED_MONITOR_INTERVAL_MS</code></td>
                            <td>100 ms</td>
                            <td><?= !empty($config['deferred_monitor_interval_ms']) ? htmlspecialchars($config['deferred_monitor_interval_ms']) . ' ms' : '<span class="text-muted">-</span>' ?></td>
                        </tr>
                        <tr>
                            <td>Curl Timeout</td>
                            <td><code>FPP_STREAM_CURL_TIMEOUT</code></td>
                            <td>30 s</td>
                            <td><?= !empty($config['curl_timeout_s']) ? htmlspecialchars($config['curl_timeout_s']) . ' s' : '<span class="text-muted">-</span>' ?></td>
                        </tr>
                        <tr>
                            <td>Connect Timeout</td>
                            <td><code>FPP_STREAM_CURL_CONNECT_TIMEOUT</code></td>
                            <td>10 s</td>
                            <td><?= !empty($config['curl_connect_timeout_s']) ? htmlspecialchars($config['curl_connect_timeout_s']) . ' s' : '<span class="text-muted">-</span>' ?></td>
                        </tr>
                        <tr>
                            <td>Max Sync Retries</td>
                            <td><code>FPP_STREAM_MAX_SYNC_RETRIES</code></td>
                            <td>3</td>
                            <td><?= !empty($config['max_sync_retries']) ? htmlspecialchars($config['max_sync_retries']) : '<span class="text-muted">-</span>' ?></td>
                        </tr>
                        <tr>
                            <td>Max Queue Size</td>
                            <td><code>FPP_STREAM_MAX_QUEUE_SIZE</code></td>
                            <td>1000</td>
                            <td><?= !empty($config['max_queue_size']) ? htmlspecialchars($config['max_queue_size']) : '<span class="text-muted">-</span>' ?></td>
                        </tr>
                        <tr>
                            <td>Read Buffer Size</td>
                            <td><code>FPP_STREAM_READ_BUFFER_SIZE</code></td>
                            <td>16384 bytes</td>
                            <td><?= !empty($config['read_buffer_size']) ? number_format($config['read_buffer_size'] / 1024, 0) . ' KB' : '<span class="text-muted">-</span>' ?></td>
                        </tr>
                        <tr>
                            <td>Backend URL Override</td>
                            <td><code>FPP_STREAM_BACKEND_URL</code></td>
                            <td><em>none</em></td>
                            <td><?= !empty($config['backend_url']) && !empty(getenv('FPP_STREAM_BACKEND_URL')) ? htmlspecialchars($config['backend_url']) : '<span class="text-muted">-</span>' ?></td>
                        </tr>
                    </tbody>
                </table>
                <details class="mt-2">
                    <summary class="small text-muted" style="cursor: pointer;">Example config file</summary>
                    <pre class="bg-dark text-light p-2 rounded small mt-1"># /home/fpp/media/config/plugin.fpp-stream-plugin
# Uncomment and modify as needed. Restart FPPD after changes.

#FPP_STREAM_FILE_SYNC_INTERVAL_MS=5000
#FPP_STREAM_MEDIA_SYNC_THROTTLE_MS=250
#FPP_STREAM_CURL_TIMEOUT=30
#FPP_STREAM_CURL_CONNECT_TIMEOUT=10
#FPP_STREAM_MAX_SYNC_RETRIES=3</pre>
                </details>
            </div>
        </div>
    </details>

    <!-- About -->
    <div class="small text-muted">
        By Aaron Brazier &middot; MIT License &middot;
        <a href="https://github.com/RunOnYourOwn/fpp-stream-plugin" target="_blank">Documentation</a> &middot;
        <a href="https://github.com/RunOnYourOwn/fpp-stream-plugin/issues" target="_blank">Report Issue</a>
    </div>
</div>

<script>
var refreshInterval = null;
var scanBaseUrl = '<?= htmlspecialchars(parse_url(str_replace("fpp-stream-status", "fpp-stream-scan", $usedUrl), PHP_URL_PATH)) ?>';

function triggerScan() {
    var btn = document.getElementById('btnScanNow');
    var result = document.getElementById('scanResult');
    btn.disabled = true;
    btn.textContent = 'Scanning...';
    result.textContent = '';

    fetch(scanBaseUrl)
        .then(function(r) { return r.json(); })
        .then(function(data) {
            btn.disabled = false;
            btn.textContent = 'Scan Music Directory';
            if (data.status === 'ok') {
                var msg = data.total_files + ' file(s) found';
                if (data.new_files > 0) msg += ', ' + data.new_files + ' new';
                if (data.deleted_files > 0) msg += ', ' + data.deleted_files + ' deleted';
                result.innerHTML = '<span class="text-success">' + msg + '</span>';
            } else {
                result.innerHTML = '<span class="text-danger">Scan failed (could not open directory)</span>';
            }
            setTimeout(function() { result.textContent = ''; }, 8000);
        })
        .catch(function(err) {
            btn.disabled = false;
            btn.textContent = 'Scan Music Directory';
            result.innerHTML = '<span class="text-danger">Error: ' + err.message + '</span>';
        });
}

function startAutoRefresh() {
    if (refreshInterval) clearInterval(refreshInterval);
    refreshInterval = setInterval(function() {
        if (document.getElementById('autoRefresh').checked) {
            location.reload();
        }
    }, 10000);
    updateLastRefresh();
}

function updateLastRefresh() {
    var el = document.getElementById('lastRefresh');
    if (el) {
        el.textContent = new Date().toLocaleTimeString();
    }
}

document.getElementById('autoRefresh').addEventListener('change', function() {
    if (this.checked) {
        startAutoRefresh();
    } else {
        if (refreshInterval) clearInterval(refreshInterval);
    }
});

updateLastRefresh();
</script>
