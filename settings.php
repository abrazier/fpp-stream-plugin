<?php
// FPP Stream Plugin - Settings Page
// Displays all configurable environment variables with current active values

// Fetch current config from the plugin API
$possibleUrls = [
    "http://127.0.0.1/api/plugin-apis/fpp-stream-status",
    "http://127.0.0.1/fpp-stream-status",
];

$config = [];
foreach ($possibleUrls as $url) {
    $ch = curl_init($url);
    curl_setopt($ch, CURLOPT_RETURNTRANSFER, true);
    curl_setopt($ch, CURLOPT_TIMEOUT, 2);
    $response = curl_exec($ch);
    $httpCode = curl_getinfo($ch, CURLINFO_HTTP_CODE);
    curl_close($ch);

    if ($httpCode == 200 && $response) {
        $data = json_decode($response, true);
        $config = $data['config'] ?? [];
        break;
    }
}

// Define all settings with their metadata
$settings = [
    [
        'env' => 'FPP_STREAM_FILE_SYNC_INTERVAL_MS',
        'name' => 'File Sync Interval',
        'default' => '5000',
        'unit' => 'ms',
        'active' => isset($config['file_sync_interval_ms']) ? $config['file_sync_interval_ms'] . ' ms' : null,
        'description' => 'How often the plugin checks the sync queue and uploads pending files to the backend.',
    ],
    [
        'env' => 'FPP_STREAM_MEDIA_SYNC_THROTTLE_MS',
        'name' => 'Media Sync Throttle',
        'default' => '250',
        'unit' => 'ms',
        'active' => isset($config['media_sync_throttle_ms']) ? $config['media_sync_throttle_ms'] . ' ms' : null,
        'description' => 'Minimum interval between timing updates sent to the backend during playback. Lower values increase responsiveness but use more bandwidth.',
    ],
    [
        'env' => 'FPP_STREAM_DEFERRED_MONITOR_INTERVAL_MS',
        'name' => 'Deferred Monitor Interval',
        'default' => '100',
        'unit' => 'ms',
        'active' => isset($config['deferred_monitor_interval_ms']) ? $config['deferred_monitor_interval_ms'] . ' ms' : null,
        'description' => 'How often the plugin processes deferred file monitoring operations (add/remove watches).',
    ],
    [
        'env' => 'FPP_STREAM_CURL_TIMEOUT',
        'name' => 'Curl Request Timeout',
        'default' => '30',
        'unit' => 's',
        'active' => isset($config['curl_timeout_s']) ? $config['curl_timeout_s'] . ' s' : null,
        'description' => 'Maximum time allowed for a file upload HTTP request to complete.',
    ],
    [
        'env' => 'FPP_STREAM_CURL_CONNECT_TIMEOUT',
        'name' => 'Curl Connect Timeout',
        'default' => '10',
        'unit' => 's',
        'active' => isset($config['curl_connect_timeout_s']) ? $config['curl_connect_timeout_s'] . ' s' : null,
        'description' => 'Maximum time allowed to establish a connection to the backend server.',
    ],
    [
        'env' => 'FPP_STREAM_MAX_SYNC_RETRIES',
        'name' => 'Max Sync Retries',
        'default' => '3',
        'unit' => '',
        'active' => isset($config['max_sync_retries']) ? $config['max_sync_retries'] : null,
        'description' => 'Number of times to retry a failed file sync before giving up.',
    ],
    [
        'env' => 'FPP_STREAM_MAX_QUEUE_SIZE',
        'name' => 'Max Queue Size',
        'default' => '1000',
        'unit' => 'files',
        'active' => isset($config['max_queue_size']) ? $config['max_queue_size'] : null,
        'description' => 'Maximum number of files that can be queued in any processing queue. Prevents resource exhaustion.',
    ],
    [
        'env' => 'FPP_STREAM_READ_BUFFER_SIZE',
        'name' => 'Read Buffer Size',
        'default' => '16384',
        'unit' => 'bytes',
        'active' => isset($config['read_buffer_size']) ? number_format($config['read_buffer_size'] / 1024, 0) . ' KB' : null,
        'description' => 'Buffer size for reading files during checksum calculation.',
    ],
];
?>

<div class="container-fluid">
    <h2>FPP Stream Plugin Settings</h2>
    <p class="text-muted">
        All settings are configured via environment variables. Set them in
        <code>/home/fpp/media/config/plugin.fpp-stream-plugin</code> or your system environment
        before starting FPPD. Changes require an FPPD restart to take effect.
    </p>

    <?php if (empty($config)): ?>
        <div class="alert alert-warning">
            Unable to fetch current configuration from plugin. Values shown are defaults only.
        </div>
    <?php endif; ?>

    <div class="card">
        <div class="card-header"><h4>Environment Variables</h4></div>
        <div class="card-body">
            <table class="table table-sm table-hover">
                <thead>
                    <tr>
                        <th>Setting</th>
                        <th>Environment Variable</th>
                        <th>Default</th>
                        <th>Active Value</th>
                        <th>Description</th>
                    </tr>
                </thead>
                <tbody>
                    <?php foreach ($settings as $s): ?>
                        <tr>
                            <td><strong><?= htmlspecialchars($s['name']) ?></strong></td>
                            <td><code><?= htmlspecialchars($s['env']) ?></code></td>
                            <td><?= htmlspecialchars($s['default']) ?><?= $s['unit'] ? ' ' . htmlspecialchars($s['unit']) : '' ?></td>
                            <td>
                                <?php if ($s['active'] !== null): ?>
                                    <span class="badge bg-info text-dark"><?= htmlspecialchars($s['active']) ?></span>
                                <?php else: ?>
                                    <span class="text-muted">-</span>
                                <?php endif; ?>
                            </td>
                            <td class="small"><?= htmlspecialchars($s['description']) ?></td>
                        </tr>
                    <?php endforeach; ?>
                </tbody>
            </table>
        </div>
    </div>

    <div class="card mt-3">
        <div class="card-header"><h4>Example Configuration</h4></div>
        <div class="card-body">
            <p class="small">Create or edit <code>/home/fpp/media/config/plugin.fpp-stream-plugin</code>:</p>
            <pre class="bg-dark text-light p-3 rounded small"># FPP Stream Plugin Configuration
# Uncomment and modify values as needed

# File sync interval (how often uploads are processed)
#FPP_STREAM_FILE_SYNC_INTERVAL_MS=5000

# Media sync throttle (timing update frequency during playback)
#FPP_STREAM_MEDIA_SYNC_THROTTLE_MS=250

# Deferred monitor interval (file watch processing frequency)
#FPP_STREAM_DEFERRED_MONITOR_INTERVAL_MS=100

# HTTP timeouts
#FPP_STREAM_CURL_TIMEOUT=30
#FPP_STREAM_CURL_CONNECT_TIMEOUT=10

# Retry and queue limits
#FPP_STREAM_MAX_SYNC_RETRIES=3
#FPP_STREAM_MAX_QUEUE_SIZE=1000

# Read buffer size for checksum calculation
#FPP_STREAM_READ_BUFFER_SIZE=16384</pre>
        </div>
    </div>

    <?php if (!empty($config['music_dir'])): ?>
    <div class="card mt-3">
        <div class="card-header"><h4>Runtime Information</h4></div>
        <div class="card-body">
            <table class="table table-sm">
                <tr><th>Music Directory:</th><td><code><?= htmlspecialchars($config['music_dir']) ?></code></td></tr>
                <tr><th>Backend URL:</th><td><?= htmlspecialchars($config['backend_url'] ?? 'Not registered') ?></td></tr>
                <tr><th>Backend Registered:</th><td><?= (!empty($config['backend_registered'])) ? '<span class="badge bg-success">Yes</span>' : '<span class="badge bg-warning">No</span>' ?></td></tr>
            </table>
        </div>
    </div>
    <?php endif; ?>
</div>
