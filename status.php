<?php
// FPP Stream Plugin - Status Page

// Try different possible endpoint paths
$possibleUrls = [
    "http://127.0.0.1/api/plugin-apis/fpp-stream-status",
    "http://127.0.0.1/fpp-stream-status", 
    "http://127.0.0.1/api/fpp-stream-status",
    "http://localhost/api/plugin-apis/fpp-stream-status",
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
                                <td><?= (!empty($status['backend_registered']) && $status['backend_registered']) ? '<span class="badge bg-success">Yes</span>' : '<span class="badge bg-warning">No</span>' ?></td>
                            </tr>
                            <tr>
                                <th>Backend URL:</th>
                                <td><?= htmlspecialchars($status['backend_url'] ?? 'Not configured') ?></td>
                            </tr>
                            <tr>
                                <th>Files Monitored:</th>
                                <td><?= htmlspecialchars($status['files_monitored'] ?? '0') ?></td>
                            </tr>
                            <tr>
                                <th>Files Synced:</th>
                                <td><?= htmlspecialchars($status['files_synced'] ?? '0') ?></td>
                            </tr>
                            <tr>
                                <th>Pending Sync:</th>
                                <td><?= htmlspecialchars($status['queue_size'] ?? '0') ?></td>
                            </tr>
                            <tr>
                                <th>MultiSync Active:</th>
                                <td><?= (!empty($status['multisync_registered']) && $status['multisync_registered']) ? '<span class="badge bg-success">Yes</span>' : '<span class="badge bg-secondary">No</span>' ?></td>
                            </tr>
                        </table>
                    <?php else: ?>
                        <div class="alert alert-warning">
                            Unable to fetch plugin status. Make sure FPPD is running and the plugin compiled successfully.
                        </div>
                        <p><small>Tried URLs:</small></p>
                        <ul class="small">
                            <?php foreach ($possibleUrls as $url): ?>
                                <li><?= htmlspecialchars($url) ?></li>
                            <?php endforeach; ?>
                        </ul>
                    <?php endif; ?>
                </div>
            </div>
        </div>
        
        <div class="col-md-6">
            <div class="card">
                <div class="card-header"><h4>Backend Registration</h4></div>
                <div class="card-body">
                    <p>To connect this plugin to your streaming backend, the backend must register itself with this FPP instance.</p>
                    
                    <p>The backend should call:</p>
                    <pre>POST http://&lt;fpp-ip&gt;/api/plugin-apis/fpp-stream/register
{
    "backend_url": "http://your-backend:8000"
}</pre>
                    
                    <p>Once registered, audio files will automatically sync and timing data will be pushed during playback.</p>
                </div>
            </div>
        </div>
    </div>
    
    <?php if (!empty($status['current_song'])): ?>
    <div class="row mt-3">
        <div class="col-12">
            <div class="card">
                <div class="card-header"><h4>Current Playback</h4></div>
                <div class="card-body">
                    <table class="table table-sm">
                        <tr><th>Song:</th><td><?= htmlspecialchars($status['current_song']) ?></td></tr>
                        <tr><th>Position:</th><td><?= htmlspecialchars($status['seconds_elapsed'] ?? '0') ?>s</td></tr>
                    </table>
                </div>
            </div>
        </div>
    </div>
    <?php endif; ?>
    
    <?php if (!empty($usedUrl)): ?>
    <div class="row mt-3">
        <div class="col-12">
            <small class="text-muted">Connected via: <?= htmlspecialchars($usedUrl) ?></small>
        </div>
    </div>
    <?php endif; ?>
</div>
