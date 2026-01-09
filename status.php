<?php
// FPP Stream Plugin - Status Page

// Get plugin status from the plugin's HTTP endpoint
$statusUrl = "http://127.0.0.1/api/plugin/fpp-stream-status";
$status = [];

$ch = curl_init($statusUrl);
curl_setopt($ch, CURLOPT_RETURNTRANSFER, true);
curl_setopt($ch, CURLOPT_TIMEOUT, 5);
$response = curl_exec($ch);
$httpCode = curl_getinfo($ch, CURLINFO_HTTP_CODE);
curl_close($ch);

if ($httpCode == 200 && $response) {
    $status = json_decode($response, true);
}
?>

<div class="container-fluid">
    <h2>FPP Stream Plugin Status</h2>
    
    <div class="row">
        <div class="col-md-6">
            <div class="card">
                <div class="card-header">
                    <h4>Plugin Status</h4>
                </div>
                <div class="card-body">
                    <?php if (!empty($status)): ?>
                        <table class="table table-sm">
                            <tr>
                                <th>Backend Registered:</th>
                                <td>
                                    <?php if (!empty($status['backend_registered']) && $status['backend_registered']): ?>
                                        <span class="badge badge-success">Yes</span>
                                    <?php else: ?>
                                        <span class="badge badge-warning">No</span>
                                    <?php endif; ?>
                                </td>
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
                                <td>
                                    <?php if (!empty($status['multisync_registered']) && $status['multisync_registered']): ?>
                                        <span class="badge badge-success">Yes</span>
                                    <?php else: ?>
                                        <span class="badge badge-secondary">No</span>
                                    <?php endif; ?>
                                </td>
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
                <div class="card-header">
                    <h4>Backend Registration</h4>
                </div>
                <div class="card-body">
                    <p>To connect this plugin to your streaming backend, the backend must register itself with this FPP instance.</p>
                    
                    <p>The backend should call:</p>
                    <pre>POST http://&lt;fpp-ip&gt;/api/plugin/fpp-stream/register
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
                <div class="card-header">
                    <h4>Current Playback</h4>
                </div>
                <div class="card-body">
                    <table class="table table-sm">
                        <tr>
                            <th>Song:</th>
                            <td><?= htmlspecialchars($status['current_song']) ?></td>
                        </tr>
                        <tr>
                            <th>Position:</th>
                            <td><?= htmlspecialchars($status['seconds_elapsed'] ?? '0') ?>s</td>
                        </tr>
                    </table>
                </div>
            </div>
        </div>
    </div>
    <?php endif; ?>
</div>
