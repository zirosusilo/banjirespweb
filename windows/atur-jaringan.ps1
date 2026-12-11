# Jalankan sebagai Administrator pada laptop dan ESP8266 yang memakai Wi-Fi/hotspot sama.
# Skrip ini hanya membuka port dashboard di firewall lokal; IP laptop tetap dari DHCP.
param(
  [string]$InterfaceAlias,
  [int]$Port = 3000,
  [switch]$Pulihkan
)
$ErrorActionPreference = 'Stop'
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
  throw 'Jalankan PowerShell sebagai Administrator.'
}
if (-not $InterfaceAlias) {
  $adapter = Get-NetAdapter | Where-Object {
    $_.Status -eq 'Up' -and $_.InterfaceDescription -match 'Wi-Fi|Wireless|WLAN'
  } | Select-Object -First 1
} else {
  $adapter = Get-NetAdapter -Name $InterfaceAlias
}
if (-not $adapter) { throw 'Adapter Wi-Fi tidak ditemukan. Jalankan Get-NetAdapter lalu isi -InterfaceAlias.' }

$names = 'SIAGA-LoRa-Lokal', 'SIAGA-LoRa-TCP', 'SIAGA-LoRa-UDP'
foreach ($name in $names) {
  Get-NetFirewallRule -Name $name -ErrorAction SilentlyContinue | Remove-NetFirewallRule
}
if ($Pulihkan) {
  'Aturan firewall SIAGA-LoRa dihapus. Alamat IP tidak diubah.'
  return
}

New-NetFirewallRule -Name 'SIAGA-LoRa-TCP' -DisplayName 'SIAGA-LoRa dashboard (TCP)' `
  -Direction Inbound -Action Allow -Protocol TCP -LocalPort $Port `
  -RemoteAddress LocalSubnet -InterfaceAlias $adapter.Name -Profile Any | Out-Null
New-NetFirewallRule -Name 'SIAGA-LoRa-UDP' -DisplayName 'SIAGA-LoRa deteksi server (UDP)' `
  -Direction Inbound -Action Allow -Protocol UDP -LocalPort $Port `
  -RemoteAddress LocalSubnet -InterfaceAlias $adapter.Name -Profile Any | Out-Null

$manual = Get-NetIPAddress -InterfaceIndex $adapter.ifIndex -AddressFamily IPv4 -ErrorAction SilentlyContinue |
  Where-Object { $_.PrefixOrigin -eq 'Manual' }
if ($manual) {
  Write-Warning "Adapter $($adapter.Name) memakai IP manual. Kembalikan ke DHCP agar mengikuti Wi-Fi/hotspot: Set-NetIPInterface -InterfaceIndex $($adapter.ifIndex) -AddressFamily IPv4 -Dhcp Enabled"
}
$addresses = Get-NetIPAddress -InterfaceIndex $adapter.ifIndex -AddressFamily IPv4 -ErrorAction SilentlyContinue |
  Where-Object { $_.IPAddress -notlike '169.254.*' } | Select-Object -ExpandProperty IPAddress
"Port $Port (TCP+UDP) dibuka untuk subnet lokal pada adapter $($adapter.Name)."
if ($addresses) {
  $urls = @($addresses | ForEach-Object { "http://${_}:$Port" })
  "Alamat dashboard: $($urls -join '  ')"
} else {
  'Belum ada alamat IPv4. Sambungkan laptop ke Wi-Fi/hotspot lalu jalankan lagi.'
}
