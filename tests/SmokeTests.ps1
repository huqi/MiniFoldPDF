param([string]$Executable)
$ErrorActionPreference = 'Stop'

if ($Executable) {
	$executablePath = [IO.Path]::GetFullPath($Executable)
}
else {
	$executablePath = Join-Path $PSScriptRoot '..\x64\Debug\MiniFoldPDF.exe'
}
if (-not (Test-Path -LiteralPath $executablePath -PathType Leaf)) {
	throw "Executable not found: $executablePath"
}

function From-CodePoints([int[]]$codePoints) {
	return -join ($codePoints | ForEach-Object { [char]$_ })
}

function Assert-Contains([string]$text, [string]$expected, [string]$message) {
	if (-not $text.Contains($expected)) {
		throw "$message Expected: $expected"
	}
}

$testRoot = Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid().ToString('N'))
$runtime = Join-Path $testRoot 'runtime'
$emptyFolder = Join-Path $testRoot 'empty'
$imageFolder = Join-Path $testRoot 'TrailingFolder'
$stdoutFile = Join-Path $testRoot 'stdout.txt'
$stderrFile = Join-Path $testRoot 'stderr.txt'
$copiedExecutable = Join-Path $runtime 'MiniFoldPDF.exe'
$iniPath = Join-Path $runtime 'MiniFoldPDF.ini'

function Invoke-MiniFoldPdf([string[]]$arguments) {
	$quotedArguments = foreach ($argument in $arguments) {
		$escapedArgument = $argument.Replace('"', '\"')
		$escapedArgument = [regex]::Replace($escapedArgument, '(\\+)$', '$1$1')
		'"' + $escapedArgument + '"'
	}
	$process = Start-Process -FilePath $copiedExecutable `
		-ArgumentList ($quotedArguments -join ' ') `
		-WorkingDirectory $runtime `
		-RedirectStandardOutput $stdoutFile `
		-RedirectStandardError $stderrFile `
		-NoNewWindow -PassThru -Wait
	[pscustomobject]@{
		ExitCode = $process.ExitCode
		Output = [IO.File]::ReadAllText($stdoutFile, [Text.Encoding]::Unicode)
		Error = [IO.File]::ReadAllText($stderrFile, [Text.Encoding]::Unicode)
	}
}

try {
	New-Item -ItemType Directory -Path $runtime, $emptyFolder, $imageFolder | Out-Null
	Copy-Item -LiteralPath $executablePath -Destination $copiedExecutable

	$help = Invoke-MiniFoldPdf @('--help')
	if ($help.ExitCode -ne 0) { throw "--help exit code: $($help.ExitCode)" }
	$usageText = (From-CodePoints @(0x7528, 0x6CD5, 0xFF1A)) + 'MiniFoldPDF'
	Assert-Contains $help.Output $usageText 'Help output is not localized.'

	$invalidArguments = Invoke-MiniFoldPdf @('--unknown')
	if ($invalidArguments.ExitCode -ne 2) { throw "Invalid argument exit code: $($invalidArguments.ExitCode)" }
	$invalidText = From-CodePoints @(0x547D, 0x4EE4, 0x884C, 0x53C2, 0x6570, 0x65E0, 0x6548, 0x3002)
	Assert-Contains $invalidArguments.Error $invalidText 'Invalid argument message is missing.'

	$originalIni = '[ImageCompression]' + "`r`n" +
		'JpegQuality=bad' + "`r`n" +
		'ResizeToA4=maybe' + "`r`n" +
		'ShowImageNames=perhaps' + "`r`n" +
		'Preserve=keep' + "`r`n"
	[IO.File]::WriteAllText($iniPath, $originalIni, [Text.Encoding]::ASCII)

	$fallback = Invoke-MiniFoldPdf @($emptyFolder)
	if ($fallback.ExitCode -ne 0) { throw "Empty-folder exit code: $($fallback.ExitCode)" }
	$qualityLabel = 'JPEG ' + (From-CodePoints @(0x8D28, 0x91CF, 0xFF1A))
	$resizeLabel = (From-CodePoints @(0x7F29, 0x653E, 0x81F3)) + ' A4' + [char]0xFF1A
	$namesLabel = From-CodePoints @(0x663E, 0x793A, 0x56FE, 0x7247, 0x6587, 0x4EF6, 0x540D, 0xFF1A)
	Assert-Contains $fallback.Output ($qualityLabel + '88%') 'Invalid JPEG quality did not use its default.'
	Assert-Contains $fallback.Output ($resizeLabel + (From-CodePoints @(0x5426))) 'Invalid resize setting did not use its default.'
	Assert-Contains $fallback.Output ($namesLabel + (From-CodePoints @(0x5426))) 'Invalid filename setting did not use its default.'
	if ([IO.File]::ReadAllText($iniPath, [Text.Encoding]::ASCII) -cne $originalIni) {
		throw 'Invalid settings overwrote the existing INI file.'
	}

	Add-Type -AssemblyName System.Drawing
	$bitmap = New-Object System.Drawing.Bitmap -ArgumentList 12, 8
	try {
		$bitmap.SetPixel(0, 0, [System.Drawing.Color]::Orange)
		$bitmap.Save((Join-Path $imageFolder 'image1.jpg'), [System.Drawing.Imaging.ImageFormat]::Jpeg)
	}
	finally {
		$bitmap.Dispose()
	}

	$folderWithSeparator = $imageFolder + [IO.Path]::DirectorySeparatorChar
	$pdfRun = Invoke-MiniFoldPdf @(
		'--jpeg-quality', '82',
		'--resize-to-a4', 'false',
		'--show-image-names', 'true',
		$folderWithSeparator)
	if ($pdfRun.ExitCode -ne 0) { throw "PDF generation exit code: $($pdfRun.ExitCode)" }
	Assert-Contains $pdfRun.Output ($qualityLabel + '82%') 'Command-line JPEG quality was not displayed.'
	Assert-Contains $pdfRun.Output ($resizeLabel + (From-CodePoints @(0x5426))) 'Command-line resize setting was not displayed.'
	Assert-Contains $pdfRun.Output ($namesLabel + (From-CodePoints @(0x662F))) 'Command-line filename setting was not displayed.'

	$pdfPath = Join-Path $imageFolder 'TrailingFolder.pdf'
	if (-not (Test-Path -LiteralPath $pdfPath -PathType Leaf)) {
		throw 'A path ending in a separator did not produce the expected PDF.'
	}
	$pdfHeader = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($pdfPath), 0, 5)
	if ($pdfHeader -ne '%PDF-') { throw 'Generated file is not a PDF.' }

	Write-Output 'MiniFoldPDF smoke tests passed.'
}
finally {
	if (Test-Path -LiteralPath $testRoot) {
		Remove-Item -LiteralPath $testRoot -Recurse -Force
	}
}
