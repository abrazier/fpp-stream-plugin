<?php
// FPP Stream Plugin - Main Page (Status, Settings, About)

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
?>

<div class="container-fluid" id="fpp-stream-status-page">
    <h2>FPP Stream Plugin</h2>
    <p class="text-muted small">Synchronized audio streaming for your light show. Mobile devices stream audio perfectly in sync with your sequences via MultiSync timing.</p>

    <?php if (empty($status)): ?>
        <div class="alert alert-warning">
            <strong>Plugin not responding.</strong> Make sure FPPD is running and the plugin loaded successfully.
            Check <em>Status &rarr; FPPD Log</em> for errors.
        </div>
    <?php endif; ?>

    <!-- Connection & Playback Row -->
    <div class="row">
        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h5 class="mb-0">Connection</h5></div>
                <div class="card-body">
                    <?php if (!empty($status)): ?>
                        <table class="table table-sm mb-0">
                            <tr>
                                <th>Backend:</th>
                                <td>
                                    <?php if (!empty($config['backend_registered']) && $config['backend_registered']): ?>
                                        <span class="badge bg-success">Connected</span>
                                        <span class="ms-1 small"><?= htmlspecialchars($config['backend_url'] ?? '') ?></span>
                                    <?php else: ?>
                                        <span class="badge bg-warning text-dark">Waiting for registration</span>
                                        <br><small class="text-muted">The backend will register automatically when it starts</small>
                                    <?php endif; ?>
                                </td>
                            </tr>
                            <tr>
                                <th>Music Dir:</th>
                                <td><code class="small"><?= htmlspecialchars($config['music_dir'] ?? 'Unknown') ?></code></td>
                            </tr>
                            <tr>
                                <th>Files Monitored:</th>
                                <td><?= htmlspecialchars($metrics['files_being_monitored'] ?? '0') ?></td>
                            </tr>
                        </table>
                    <?php else: ?>
                        <p class="text-muted mb-0">Unable to reach plugin API</p>
                    <?php endif; ?>
                </div>
            </div>
        </div>

        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h5 class="mb-0">Now Playing</h5></div>
                <div class="card-body">
                    <?php if (!empty($timing['current_song'])): ?>
                        <table class="table table-sm mb-0">
                            <tr><th>Song:</th><td><?= htmlspecialchars($timing['current_song']) ?></td></tr>
                            <tr><th>Status:</th><td><?= htmlspecialchars($timing['status_name'] ?? 'Unknown') ?></td></tr>
                            <tr><th>Time:</th><td><?= htmlspecialchars($timing['time_elapsed'] ?? '0:00') ?> / <?= htmlspecialchars($timing['time_remaining'] ?? '0:00') ?></td></tr>
                            <tr><th>Playlist:</th><td><?= htmlspecialchars($timing['playlist_name'] ?? $timing['current_playlist']['playlist'] ?? 'None') ?></td></tr>
                        </table>
                    <?php else: ?>
                        <p class="text-muted mb-0">No song playing</p>
                    <?php endif; ?>
                </div>
            </div>
        </div>
    </div>

    <!-- File Sync & Actions Row -->
    <div class="row mt-3">
        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h5 class="mb-0">File Sync</h5></div>
                <div class="card-body">
                    <?php if (!empty($metrics)): ?>
                        <table class="table table-sm mb-0">
                            <tr>
                                <th>Syncs:</th>
                                <td>
                                    <span class="text-success"><?= htmlspecialchars($metrics['sync_success_count'] ?? '0') ?> succeeded</span>
                                    <?php if (($metrics['sync_fail_count'] ?? 0) > 0): ?>
                                        / <span class="text-danger"><?= htmlspecialchars($metrics['sync_fail_count']) ?> failed</span>
                                    <?php endif; ?>
                                </td>
                            </tr>
                            <tr><th>File Events:</th><td><?= htmlspecialchars($metrics['total_file_events'] ?? '0') ?> total (<?= htmlspecialchars($metrics['file_created_events'] ?? '0') ?> created, <?= htmlspecialchars($metrics['file_deleted_events'] ?? '0') ?> deleted)</td></tr>
                        </table>
                    <?php endif; ?>
                    <?php if (!empty($queues)): ?>
                        <?php
                        $maxQueue = $config['max_queue_size'] ?? 1000;
                        $syncQueue = $queues['files_to_sync'] ?? 0;
                        $monitorQueue = $queues['files_to_monitor'] ?? 0;
                        $removeQueue = $queues['files_to_remove'] ?? 0;
                        $deleteQueue = $queues['files_to_delete'] ?? 0;
                        $totalQueued = $syncQueue + $monitorQueue + $removeQueue + $deleteQueue;
                        ?>
                        <h6 class="mt-3 mb-1">Queues</h6>
                        <?php if ($totalQueued == 0): ?>
                            <span class="text-muted small">All queues empty</span>
                        <?php else: ?>
                            <table class="table table-sm small mb-0">
                                <?php if ($syncQueue > 0): ?><tr><td>Sync: <?= $syncQueue ?></td></tr><?php endif; ?>
                                <?php if ($monitorQueue > 0): ?><tr><td>Monitor: <?= $monitorQueue ?></td></tr><?php endif; ?>
                                <?php if ($removeQueue > 0): ?><tr><td>Remove: <?= $removeQueue ?></td></tr><?php endif; ?>
                                <?php if ($deleteQueue > 0): ?><tr><td>Delete: <?= $deleteQueue ?></td></tr><?php endif; ?>
                            </table>
                        <?php endif; ?>
                    <?php endif; ?>
                </div>
            </div>
        </div>

        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h5 class="mb-0">Actions</h5></div>
                <div class="card-body">
                    <div style="margin-bottom: 10px;">
                        <button class="btn btn-primary btn-sm" id="btnScanNow" onclick="triggerScan()">Scan Music Directory</button>
                        <span id="scanResult" class="ms-2 small"></span>
                    </div>
                    <p class="small text-muted" style="margin-bottom: 15px;">
                        Re-scans the music directory and queues any new files for sync to the backend.
                    </p>
                    <div style="border-top: 1px solid #dee2e6; padding-top: 10px;">
                        <label style="cursor: pointer; font-size: 0.85em;">
                            <input type="checkbox" id="autoRefresh" checked style="margin-right: 5px; vertical-align: middle;">
                            Auto-refresh (10s)
                        </label>
                        <br>
                        <span class="text-muted" style="font-size: 0.8em;" id="lastRefresh"></span>
                    </div>
                </div>
            </div>
        </div>
    </div>

    <!-- Settings -->
    <div class="row mt-3">
        <div class="col-12">
            <div class="card">
                <div class="card-header"><h5 class="mb-0">Settings</h5></div>
                <div class="card-body">
                    <p class="small text-muted">
                        All settings are configured via environment variables in
                        <code>/home/fpp/media/config/plugin.fpp-stream-plugin</code>.
                        Changes require an FPPD restart.
                    </p>
                    <table class="table table-sm table-hover small">
                        <thead>
                            <tr>
                                <th>Setting</th>
                                <th>Environment Variable</th>
                                <th>Default</th>
                                <th>Active</th>
                                <th>Description</th>
                            </tr>
                        </thead>
                        <tbody>
                            <tr>
                                <td>File Sync Interval</td>
                                <td><code>FPP_STREAM_FILE_SYNC_INTERVAL_MS</code></td>
                                <td>5000 ms</td>
                                <td><?= !empty($config['file_sync_interval_ms']) ? htmlspecialchars($config['file_sync_interval_ms']) . ' ms' : '<span class="text-muted">-</span>' ?></td>
                                <td>How often pending files are uploaded to the backend</td>
                            </tr>
                            <tr>
                                <td>Media Sync Throttle</td>
                                <td><code>FPP_STREAM_MEDIA_SYNC_THROTTLE_MS</code></td>
                                <td>250 ms</td>
                                <td><?= !empty($config['media_sync_throttle_ms']) ? htmlspecialchars($config['media_sync_throttle_ms']) . ' ms' : '<span class="text-muted">-</span>' ?></td>
                                <td>Minimum interval between timing updates during playback</td>
                            </tr>
                            <tr>
                                <td>Deferred Monitor Interval</td>
                                <td><code>FPP_STREAM_DEFERRED_MONITOR_INTERVAL_MS</code></td>
                                <td>100 ms</td>
                                <td><?= !empty($config['deferred_monitor_interval_ms']) ? htmlspecialchars($config['deferred_monitor_interval_ms']) . ' ms' : '<span class="text-muted">-</span>' ?></td>
                                <td>File watch processing frequency</td>
                            </tr>
                            <tr>
                                <td>Curl Timeout</td>
                                <td><code>FPP_STREAM_CURL_TIMEOUT</code></td>
                                <td>30 s</td>
                                <td><?= !empty($config['curl_timeout_s']) ? htmlspecialchars($config['curl_timeout_s']) . ' s' : '<span class="text-muted">-</span>' ?></td>
                                <td>Max time for a file upload request</td>
                            </tr>
                            <tr>
                                <td>Connect Timeout</td>
                                <td><code>FPP_STREAM_CURL_CONNECT_TIMEOUT</code></td>
                                <td>10 s</td>
                                <td><?= !empty($config['curl_connect_timeout_s']) ? htmlspecialchars($config['curl_connect_timeout_s']) . ' s' : '<span class="text-muted">-</span>' ?></td>
                                <td>Max time to connect to the backend</td>
                            </tr>
                            <tr>
                                <td>Max Sync Retries</td>
                                <td><code>FPP_STREAM_MAX_SYNC_RETRIES</code></td>
                                <td>3</td>
                                <td><?= !empty($config['max_sync_retries']) ? htmlspecialchars($config['max_sync_retries']) : '<span class="text-muted">-</span>' ?></td>
                                <td>Retry count for failed file syncs</td>
                            </tr>
                            <tr>
                                <td>Max Queue Size</td>
                                <td><code>FPP_STREAM_MAX_QUEUE_SIZE</code></td>
                                <td>1000</td>
                                <td><?= !empty($config['max_queue_size']) ? htmlspecialchars($config['max_queue_size']) : '<span class="text-muted">-</span>' ?></td>
                                <td>Max files in any processing queue</td>
                            </tr>
                            <tr>
                                <td>Read Buffer Size</td>
                                <td><code>FPP_STREAM_READ_BUFFER_SIZE</code></td>
                                <td>16384 bytes</td>
                                <td><?= !empty($config['read_buffer_size']) ? number_format($config['read_buffer_size'] / 1024, 0) . ' KB' : '<span class="text-muted">-</span>' ?></td>
                                <td>Buffer size for checksum calculation</td>
                            </tr>
                            <tr>
                                <td>Backend URL Override</td>
                                <td><code>FPP_STREAM_BACKEND_URL</code></td>
                                <td><em>none</em></td>
                                <td><?= !empty($config['backend_url']) && !empty(getenv('FPP_STREAM_BACKEND_URL')) ? htmlspecialchars($config['backend_url']) : '<span class="text-muted">-</span>' ?></td>
                                <td>Override backend URL (skips registration)</td>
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
        </div>
    </div>

    <!-- About -->
    <div class="row mt-3">
        <div class="col-12">
            <div class="card">
                <div class="card-header"><h5 class="mb-0">About</h5></div>
                <div class="card-body small">
                    <table class="table table-sm mb-2" style="max-width: 400px;">
                        <tr><th>Version:</th><td>1.0</td></tr>
                        <tr><th>Author:</th><td>Aaron Brazier</td></tr>
                        <tr><th>License:</th><td>MIT</td></tr>
                        <tr><th>FPP Version:</th><td>9.0+</td></tr>
                    </table>
                    <p class="mb-1"><strong>How it works:</strong></p>
                    <ol class="mb-2">
                        <li>The plugin monitors your music folder and syncs audio files to the streaming backend</li>
                        <li>When a sequence plays, real-time timing data is sent to the backend via MultiSync</li>
                        <li>Mobile devices connect to the backend and receive synchronized audio</li>
                    </ol>
                    <p class="mb-0">
                        <a href="https://github.com/RunOnYourOwn/fpp-stream-plugin" target="_blank">Documentation</a> |
                        <a href="https://github.com/RunOnYourOwn/fpp-stream-plugin/issues" target="_blank">Report Issue</a>
                    </p>
                </div>
            </div>
        </div>
    </div>

    <?php if (!empty($usedUrl)): ?>
    <div class="row mt-2">
        <div class="col-12">
            <small class="text-muted">API: <?= htmlspecialchars($usedUrl) ?></small>
        </div>
    </div>
    <?php endif; ?>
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
        el.textContent = 'Last refresh: ' + new Date().toLocaleTimeString();
    }
}

document.getElementById('autoRefresh').addEventListener('change', function() {
    if (this.checked) {
        startAutoRefresh();
    } else {
        if (refreshInterval) clearInterval(refreshInterval);
    }
});

startAutoRefresh();
</script>
