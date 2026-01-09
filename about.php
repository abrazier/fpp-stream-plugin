<?php
// FPP Stream Plugin - About Page
?>

<div class="container-fluid">
    <h2>FPP Stream Plugin</h2>
    <p>
        This plugin enables synchronized audio streaming for your FPP light show.
        Mobile devices and web browsers can stream audio that stays perfectly in sync
        with your sequences.
    </p>
    
    <h3>Features</h3>
    <ul>
        <li>Real-time timing data via FPP's MultiSync system</li>
        <li>Automatic audio file synchronization to streaming backend</li>
        <li>Support for MP3 audio files</li>
        <li>Low-latency WebSocket-based timing updates</li>
    </ul>
    
    <h3>How It Works</h3>
    <ol>
        <li>The plugin monitors your music folder for audio files</li>
        <li>Files are automatically synced to the streaming backend</li>
        <li>When you play a sequence, timing data is pushed to connected clients</li>
        <li>Clients adjust their audio playback to stay in sync</li>
    </ol>
    
    <h3>Configuration</h3>
    <p>
        The plugin requires a backend server URL to be configured. 
        Use the <a href="plugin.php?plugin=fpp-stream-plugin&page=status.php">Status</a> page
        to register your backend.
    </p>
    
    <h3>Links</h3>
    <ul>
        <li><a href="https://github.com/abrazier/fpp-stream-plugin" target="_blank">GitHub Repository</a></li>
        <li><a href="https://github.com/abrazier/fpp-stream-plugin/issues" target="_blank">Report Issues</a></li>
    </ul>
</div>
