# Jalankan sebagai Administrator setelah tersambung ke SIAGA-LoRa-AP.
# Hanya adapter yang dipilih yang diubah. Nilai lama dicatat di konsol.
param([Parameter(Mandatory=$true)][string]$InterfaceAlias, [switch]$PulihkanDHCP)
$ErrorActionPreference = 'Stop'
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
  throw 'Jalankan PowerShell sebagai Administrator.'
}
$adapter = Get-NetAdapter -Name $InterfaceAlias
Get-NetIPConfiguration -InterfaceIndex $adapter.ifIndex | Format-List
if ($PulihkanDHCP) {
  Get-NetIPAddress -InterfaceIndex $adapter.ifIndex -AddressFamily IPv4 -ErrorAction SilentlyContinue |
    Where-Object { $_.IPAddress -eq '192.168.4.2' } | Remove-NetIPAddress -Confirm:$false
  Set-NetIPInterface -InterfaceIndex $adapter.ifIndex -AddressFamily IPv4 -Dhcp Enabled
  Set-DnsClientServerAddress -InterfaceIndex $adapter.ifIndex -ResetServerAddresses
  Get-NetFirewallRule -Name 'SIAGA-LoRa-Lokal' -ErrorAction SilentlyContinue | Remove-NetFirewallRule
  return
}
if ((netsh wlan show interfaces | Out-String) -notmatch 'SIAGA-LoRa-AP') {
  throw 'Sambungkan ke SIAGA-LoRa-AP sebelum mengubah IP.'
}
$current = Get-NetIPAddress -InterfaceIndex $adapter.ifIndex -AddressFamily IPv4 -ErrorAction SilentlyContinue
if ($current | Where-Object { $_.PrefixOrigin -eq 'Manual' -and $_.IPAddress -ne '192.168.4.2' }) {
  throw 'Adapter memiliki IP manual lain. Catat dan ubah melalui Pengaturan Windows agar konfigurasi lama tidak hilang.'
}
Set-NetIPInterface -InterfaceIndex $adapter.ifIndex -AddressFamily IPv4 -Dhcp Disabled
$current | Where-Object { $_.IPAddress -ne '192.168.4.2' } | Remove-NetIPAddress -Confirm:$false
if (-not ($current | Where-Object { $_.IPAddress -eq '192.168.4.2' })) {
  New-NetIPAddress -InterfaceIndex $adapter.ifIndex -IPAddress '192.168.4.2' -PrefixLength 24
}
Get-NetFirewallRule -Name 'SIAGA-LoRa-Lokal' -ErrorAction SilentlyContinue | Remove-NetFirewallRule
New-NetFirewallRule -Name 'SIAGA-LoRa-Lokal' -DisplayName 'SIAGA-LoRa jaringan lokal' -Direction Inbound -Action Allow -Protocol TCP -LocalPort 3000 -LocalAddress '192.168.4.2' -RemoteAddress '192.168.4.0/24' -InterfaceAlias $InterfaceAlias -Profile Any
'IP laptop: 192.168.4.2. Dashboard HP: http://192.168.4.2:3000'
