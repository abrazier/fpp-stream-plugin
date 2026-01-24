<?php
// FPP Stream Plugin - Status Page

// Try different possible endpoint paths
$possibleUrls = [
    "http://127.0.0.1/api/plugin-apis/fpp-stream-status",
    "http://127.0.0.1/fpp-stream-status",
];

$status = [];
$usedUrl = "";
$httpCode = 0;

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

// Extract nested sections
$config = $status['config'] ?? [];
$metrics = $status['metrics'] ?? [];
$queues = $status['queues'] ?? [];
?>

<div class="container-fluid" id="fpp-stream-status-page">
    <h2>FPP Stream Plugin Status</h2>

    <div class="row">
        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h4>Plugin Status</h4></div>
                <div class="card-body">
                    <?php if (!empty($status)): ?>
                        <table class="table table-sm">
                            <tr>
                                <th>Backend Registered:</th>
                                <td><?= (!empty($config['backend_registered']) && $config['backend_registered']) ? '<span class="badge bg-success">Yes</span>' : '<span class="badge bg-warning">No</span>' ?></td>
                            </tr>
                            <tr>
                                <th>Backend URL:</th>
                                <td><?= htmlspecialchars($config['backend_url'] ?? 'Not configured') ?></td>
                            </tr>
                            <tr>
                                <th>Music Directory:</th>
                                <td><code><?= htmlspecialchars($config['music_dir'] ?? 'Unknown') ?></code></td>
                            </tr>
                            <tr>
                                <th>Files Monitored:</th>
                                <td><?= htmlspecialchars($metrics['files_being_monitored'] ?? '0') ?></td>
                            </tr>
                        </table>
                    <?php else: ?>
                        <div class="alert alert-warning">
                            Unable to fetch plugin status. Make sure FPPD is running.
                        </div>
                    <?php endif; ?>
                </div>
            </div>
        </div>

        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h4>File Events</h4></div>
                <div class="card-body">
                    <?php if (!empty($metrics)): ?>
                        <table class="table table-sm">
                            <tr><th>Total Events:</th><td><?= htmlspecialchars($metrics['total_file_events'] ?? '0') ?></td></tr>
                            <tr><th>Created:</th><td><?= htmlspecialchars($metrics['file_created_events'] ?? '0') ?></td></tr>
                            <tr><th>Modified:</th><td><?= htmlspecialchars($metrics['file_modified_events'] ?? '0') ?></td></tr>
                            <tr><th>Deleted:</th><td><?= htmlspecialchars($metrics['file_deleted_events'] ?? '0') ?></td></tr>
                        </table>
                    <?php endif; ?>
                </div>
            </div>
        </div>
    </div>

    <div class="row mt-3">
        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h4>Sync Status</h4></div>
                <div class="card-body">
                    <?php if (!empty($metrics)): ?>
                        <table class="table table-sm">
                            <tr><th>Syncs Succeeded:</th><td><span class="text-success"><?= htmlspecialchars($metrics['sync_success_count'] ?? '0') ?></span></td></tr>
                            <tr><th>Syncs Failed:</th><td><span class="<?= ($metrics['sync_fail_count'] ?? 0) > 0 ? 'text-danger' : '' ?>"><?= htmlspecialchars($metrics['sync_fail_count'] ?? '0') ?></span></td></tr>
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
                        <h6 class="mt-3">Queue Health</h6>
                        <table class="table table-sm small">
                            <tr><th>Sync Queue:</th><td><?= $syncQueue ?> / <?= $maxQueue ?></td></tr>
                            <tr><th>Monitor Queue:</th><td><?= $monitorQueue ?> / <?= $maxQueue ?></td></tr>
                            <tr><th>Remove Queue:</th><td><?= $removeQueue ?> / <?= $maxQueue ?></td></tr>
                            <tr><th>Delete Queue:</th><td><?= $deleteQueue ?> / <?= $maxQueue ?></td></tr>
                        </table>
                    <?php endif; ?>
                </div>
            </div>
        </div>

        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h4>Current Playback</h4></div>
                <div class="card-body">
                    <?php
                    // Fetch timing data
                    $timingUrl = str_replace('fpp-stream-status', 'fpp-stream-timing', $usedUrl);
                    $ch = curl_init($timingUrl);
                    curl_setopt($ch, CURLOPT_RETURNTRANSFER, true);
                    curl_setopt($ch, CURLOPT_TIMEOUT, 2);
                    $timingResponse = curl_exec($ch);
                    curl_close($ch);
                    $timing = json_decode($timingResponse, true) ?? [];
                    ?>
                    <?php if (!empty($timing['current_song'])): ?>
                        <table class="table table-sm">
                            <tr><th>Song:</th><td><?= htmlspecialchars($timing['current_song']) ?></td></tr>
                            <tr><th>Status:</th><td><?= htmlspecialchars($timing['status_name'] ?? 'Unknown') ?></td></tr>
                            <tr><th>Time:</th><td><?= htmlspecialchars($timing['time_elapsed'] ?? '0:00') ?> / <?= htmlspecialchars($timing['time_remaining'] ?? '0:00') ?></td></tr>
                            <tr><th>Playlist:</th><td><?= htmlspecialchars($timing['playlist_name'] ?? $timing['current_playlist']['playlist'] ?? 'None') ?></td></tr>
                        </table>
                    <?php else: ?>
                        <p class="text-muted">No song playing</p>
                    <?php endif; ?>
                </div>
            </div>
        </div>
    </div>

    <div class="row mt-3">
        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h4>Configuration</h4></div>
                <div class="card-body">
                    <?php if (!empty($config)): ?>
                        <table class="table table-sm small">
                            <tr><th>File Sync Interval:</th><td><?= ($config['file_sync_interval_ms'] ?? 0) / 1000 ?>s</td></tr>
                            <tr><th>Media Sync Throttle:</th><td><?= $config['media_sync_throttle_ms'] ?? 0 ?>ms</td></tr>
                            <tr><th>Deferred Monitor Interval:</th><td><?= $config['deferred_monitor_interval_ms'] ?? 0 ?>ms</td></tr>
                            <tr><th>Curl Timeout:</th><td><?= $config['curl_timeout_s'] ?? 0 ?>s</td></tr>
                            <tr><th>Curl Connect Timeout:</th><td><?= $config['curl_connect_timeout_s'] ?? 0 ?>s</td></tr>
                            <tr><th>Max Sync Retries:</th><td><?= $config['max_sync_retries'] ?? 0 ?></td></tr>
                            <tr><th>Max Queue Size:</th><td><?= $config['max_queue_size'] ?? 0 ?></td></tr>
                            <tr><th>Read Buffer Size:</th><td><?= number_format(($config['read_buffer_size'] ?? 0) / 1024, 0) ?> KB</td></tr>
                        </table>
                    <?php endif; ?>
                </div>
            </div>
        </div>

        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h4>Actions</h4></div>
                <div class="card-body">
                    <button class="btn btn-primary btn-sm" id="btnScanNow" onclick="triggerScan()">Scan Music Directory</button>
                    <span id="scanResult" class="ms-2 small"></span>
                    <hr>
                    <div class="form-check form-switch">
                        <input class="form-check-input" type="checkbox" id="autoRefresh" checked>
                        <label class="form-check-label small" for="autoRefresh">Auto-refresh (10s)</label>
                    </div>
                    <small class="text-muted" id="lastRefresh"></small>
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
var scanBaseUrl = '<?= htmlspecialchars(str_replace("fpp-stream-status", "fpp-stream-scan", $usedUrl)) ?>';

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
                result.innerHTML = '<span class="text-success">Scan complete</span>';
            } else {
                result.innerHTML = '<span class="text-danger">Scan failed</span>';
            }
            setTimeout(function() { result.textContent = ''; }, 5000);
        })
        .catch(function() {
            btn.disabled = false;
            btn.textContent = 'Scan Music Directory';
            result.innerHTML = '<span class="text-danger">Error</span>';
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
        var now = new Date();
        el.textContent = 'Last refresh: ' + now.toLocaleTimeString();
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
