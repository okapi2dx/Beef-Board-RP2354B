$ErrorActionPreference = 'Stop'
# Match the physical USB parent, excluding composite interface nodes.
$boards = Get-PnpDevice -PresentOnly | Where-Object {
    $_.InstanceId -match '^USB\\VID_(FEED&PID_000[03]|1CCF&PID_(1018|8048)|03EB&PID_2FFB)\\'
}
foreach ($board in $boards) {
    $paths = Get-PnpDeviceProperty -InstanceId $board.InstanceId -KeyName DEVPKEY_Device_LocationPaths
    $location = @($paths.Data)[0]
    if (!$location) { throw 'USB location unavailable' }
    $instance = $board.InstanceId.Split('\')[-1]
    # Windows generates a port-dependent instance ID for devices without a serial.
    if ($instance.Contains('&')) { $instance = '-' }
    $board.InstanceId.Substring(8,4) + $board.InstanceId.Substring(17,4) + ':' + $location + ':' + $instance
}
