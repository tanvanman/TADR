# fetch-reviews.ps1 OUT [SINCE]: fetch-reviews.sh for Windows, in Windows PowerShell 5.1 or PowerShell 7.
# Every review the automated reviewer posted on tanvanman/TADR, one JSON object a line ({pr, submitted_at,
# state, body}), oldest first; with SINCE (YYYY-MM-DD), only the newer ones, read from the pull requests
# updated since. Prints how many it wrote. It only reads.
#
# Anyone may review a public pull request, and an agent turns these bodies into rules, so the author decides
# what is kept: the maintainer's account, whose reviews start with the marker when the reviewer wrote them.
# The account is named by its id, which stays with it; a login can be given up and taken by someone else.
#
# It calls the GitHub API itself, so it needs nothing installed. It sends the token of GH_TOKEN,
# GITHUB_TOKEN or a signed-in gh when there is one; without one GitHub allows 60 requests an hour, which
# a refresh with SINCE stays under and a fetch of every pull request does not.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-reviews.ps1 reviews.jsonl 2026-12-15
param(
    [Parameter(Mandatory = $true)][string]$Out,
    [ValidatePattern('\A[0-9]{4}-[0-9]{2}-[0-9]{2}\z')][string]$Since = '0000-00-00'
)
$ErrorActionPreference = 'Stop'
$Repo = 'tanvanman/TADR'
$ReviewerId = 146598839   # tanvanman
$Marker = '<!-- tadr-pr -->'

# Windows PowerShell 5.1 may offer only TLS 1.0, which GitHub refuses.
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$Headers = @{ Accept = 'application/vnd.github+json'; 'User-Agent' = 'tadr-reviewer-precheck' }
$Token = $env:GH_TOKEN
if (-not $Token) { $Token = $env:GITHUB_TOKEN }
if (-not $Token -and (Get-Command gh -ErrorAction SilentlyContinue)) { $Token = (& gh auth token 2>$null | Out-String).Trim() }
if ($Token) { $Headers.Authorization = "Bearer $Token" }

# Every item of a list, every page of it, following the Link header. A JSON array is enumerated with
# foreach: Windows PowerShell 5.1's ConvertFrom-Json passes it on as one object.
function Get-All([string]$Url) {
    $items = New-Object System.Collections.Generic.List[object]
    while ($Url) {
        $response = Invoke-WebRequest -Uri $Url -Headers $Headers -UseBasicParsing
        foreach ($item in ($response.Content | ConvertFrom-Json)) { $items.Add($item) }
        $link = [string]::Join(',', @($response.Headers['Link']))
        $Url = if ($link -match '<([^>]+)>;\s*rel="next"') { $Matches[1] } else { $null }
    }
    return $items
}

# The API's own timestamp. PowerShell 7's ConvertFrom-Json turns it into a DateTime; 5.1 keeps the text.
function Get-Stamp($Value) {
    if ($Value -is [datetime]) { return $Value.ToUniversalTime().ToString("yyyy-MM-dd'T'HH:mm:ss'Z'") }
    return [string]$Value
}

$rows = New-Object System.Collections.Generic.List[object]
foreach ($pr in (Get-All "https://api.github.com/repos/$Repo/pulls?state=all&per_page=100")) {
    if ([string]::CompareOrdinal((Get-Stamp $pr.updated_at), $Since) -le 0) { continue }
    foreach ($review in (Get-All "https://api.github.com/repos/$Repo/pulls/$($pr.number)/reviews?per_page=100")) {
        $at = Get-Stamp $review.submitted_at
        if ($review.user.id -ne $ReviewerId) { continue }
        if (-not $review.body -or -not $review.body.StartsWith($Marker, [StringComparison]::Ordinal)) { continue }
        if ([string]::CompareOrdinal($at, $Since) -le 0) { continue }
        $rows.Add([pscustomobject][ordered]@{ pr = [int]$pr.number; submitted_at = $at; state = [string]$review.state; body = [string]$review.body })
    }
}

$sorted = @($rows | Sort-Object -Property submitted_at)
$lines = @($sorted | ForEach-Object { $_ | ConvertTo-Json -Compress })
$text = if ($lines.Count) { ($lines -join "`n") + "`n" } else { '' }
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
[System.IO.File]::WriteAllText($path, $text, (New-Object System.Text.UTF8Encoding $false))
$span = if ($sorted.Count) { ', {0} to {1}' -f $sorted[0].submitted_at.Substring(0, 10), $sorted[-1].submitted_at.Substring(0, 10) } else { '' }
Write-Output ('{0} reviews{1}' -f $sorted.Count, $span)
