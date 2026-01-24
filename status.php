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

// Extract nested config and metrics
$config = $status['config'] ?? [];
$metrics = $status['metrics'] ?? [];
?>

<div class="container-fluid">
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
                                <th>Files Monitored:</th>
                                <td><?= htmlspecialchars($metrics['files_being_monitored'] ?? '0') ?></td>
                            </tr>
                            <tr>
                                <th>File Events:</th>
                                <td><?= htmlspecialchars($metrics['total_file_events'] ?? '0') ?></td>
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
                <div class="card-header"><h4>Configuration</h4></div>
                <div class="card-body">
                    <?php if (!empty($config)): ?>
                        <table class="table table-sm small">
                            <tr><th>Sync Interval:</th><td><?= ($config['file_sync_interval_ms'] ?? 0) / 1000 ?>s</td></tr>
                            <tr><th>Curl Timeout:</th><td><?= $config['curl_timeout_s'] ?? 0 ?>s</td></tr>
                            <tr><th>Max Retries:</th><td><?= $config['max_sync_retries'] ?? 0 ?></td></tr>
                        </table>
                    <?php endif; ?>
                </div>
            </div>
        </div>
    </div>
    
    <div class="row mt-3">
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
                            <tr><th>Time:</th><td><?= htmlspecialchars($timing['time_elapsed'] ?? '0:00') ?> / <?= htmlspecialchars($timing['time_remaining'] ?? '0:00') ?></td></tr>
                            <tr><th>Playlist:</th><td><?= htmlspecialchars($timing['current_playlist']['playlist'] ?? 'None') ?></td></tr>
                        </table>
                    <?php else: ?>
                        <p class="text-muted">No song playing</p>
                    <?php endif; ?>
                </div>
            </div>
        </div>
        
        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h4>Backend Registration</h4></div>
                <div class="card-body">
                    <p class="small">The backend registers itself on startup via:</p>
                    <pre class="small">POST /api/plugin-apis/fpp-stream/register
{"backend_url": "http://backend:8080"}</pre>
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
