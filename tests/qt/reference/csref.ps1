# Ожидания tests/qt из самого C#-кода: CsRef.cs (функции C#-приложения без
# WinRT) компилируется и выполняется под .NET этой системы; вывод - строка на
# случай: функция, вход, результат (всё вне ASCII - \uXXXX).
#
#     powershell -ExecutionPolicy Bypass -File tests\qt\reference\csref.ps1
#
# Во входах \x{HHHH} - знак по номеру, \n \r \t - как обычно.
$ErrorActionPreference = 'Stop'
Add-Type -Path "$PSScriptRoot\CsRef.cs"

function U([string]$s) {
  $s = [regex]::Replace($s, '\\x\{([0-9a-fA-F]+)\}', { param($m) [char]::ConvertFromUtf32([Convert]::ToInt32($m.Groups[1].Value, 16)) })
  return $s.Replace('\n', "`n").Replace('\r', "`r").Replace('\t', "`t")
}
function Show($name, $inputs, $fn) {
  foreach ($i in $inputs) { "$name`t$i`t" + [CsRef]::Esc((& $fn (U $i))) }
}

Show 'plain' @('*bold*', '_it_', '~st~', '`code`', '```mono```', '2*3*4', 'a *b* c', '*a*b*', '_a_b_', '*a**b*',
  '*_x_*', '**', '* a *', '*a *', 'word*bold*', '(*x*)', '*x*.', '```a\nb```', '```*x*```', '_snake_case_name_',
  '*multi\nline*', '*a\r\nb*', '*a\rb*', '*а*', 'ы*а*', '_привет_ мир', '~~', 'x_y_z', '*a* *b*', '`a` and `b`',
  'http://x.com/_a_', '*a\x{00b9}*', '*x*\x{00b9}', 'x\x{00b9}*y*', '\x{2163}*y*', '*y*\x{203f}', '*1*2',
  '\x{00e9}*x*', '*x*\x{00e9}', '_x_\x{0301}', '*\x{1f600}*', 'a\x{200b}*b*', '```a``` ```b```', '``````',
  '*жирный* и _курсив_ ~зачёркнутый~') { param($s) [CsRef]::Plain($s) }

Show 'oneLine' @('a\nb', 'a\r\n\r\nb', '  a', '  a\n', ' \na', 'a\x{2028}b', 'a\x{2029}b', 'a\x{0085}b', 'a\x{00a0}b',
  'a\tb', 'a\n', 'a  b', 'a \n b', '\n', 'a\x{200b}b', 'a\x{3000}b', 'a\x{1680}b', 'a\x{202f}b', 'a\x{000b}b',
  'a\x{000c}b', 'a\x{001f}b', 'a\x{feff}b', 'Встречаемся\nв семь') { param($s) [CsRef]::OneLine($s) }

Show 'initials' @('Иван Петров', 'иван петров', 'Иван', 'Иван 123', '+7 900', '  Анна  Мария  ', '\x{1f600} Smile',
  'Smile \x{1f600}', 'a \x{1d400}bc', '\t', 'x\ty', '\x{01c6}emal \x{01c6}', '\x{00df} stra\x{00df}e', 'i i',
  '\x{00e9} \x{00e9}', 'a \x{0301}b', '  ', '', '+', '+ a', '1 2') { param($s) [CsRef]::Initials($s) }

Show 'phone' @('79001234567@s.whatsapp.net', '79001234567:12@s.whatsapp.net', '123456@lid', '120363@g.us',
  '4915112345678@s.whatsapp.net', '79001234567', '7900123456@s.whatsapp.net', '89001234567@s.whatsapp.net',
  'status@broadcast', '7:1@s.whatsapp.net', '@s.whatsapp.net') { param($s) [CsRef]::Phone($s) }

Show 'escape' @('user', 'us er', 'p@ss:w/rd', 'a-b._~', "!*'()", 'пользователь', 'a+b=c&d', '%', '#?[]',
  '\x{1f600}') { param($s) [CsRef]::Escape($s) }

foreach ($b in @(0, -1, 1, 512, 1023, 1024, 1075, 1076, 1080, 1177, 1536, 1048575, 1048576, 1310720, 1415577,
                 3355443, 10485760, 1073741824, 5000000000)) { "size`t$b`t" + [CsRef]::Esc([CsRef]::Size($b)) }
foreach ($d in @(-5, 0, 5, 59, 60, 65, 600, 3599, 3600, 7325)) { "duration`t$d`t" + [CsRef]::Duration($d) }
foreach ($m in 1..12) { "dates`t$m`t" + [CsRef]::Esc([CsRef]::ChatTimeShape((Get-Date -Year 2026 -Month $m -Day 5))) }
