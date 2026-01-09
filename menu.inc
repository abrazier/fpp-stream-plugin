<?php
// FPP Stream Plugin - Menu entries
// This file defines the menu items shown in FPP's sidebar

$pluginName = "fpp-stream-plugin";

// Add menu items under the plugin
$menu = [
    'fpp-stream-plugin' => [
        'name' => 'FPP Stream',
        'icon' => 'fas fa-broadcast-tower',
        'children' => [
            'status' => [
                'name' => 'Status',
                'file' => 'status.php'
            ],
            'about' => [
                'name' => 'About',
                'file' => 'about.php'
            ]
        ]
    ]
];
