local u=ui
local data={
 {8,'FIGlet','NetBSD pkgsrc  •  ASCII banners','فیگلت','ساخت بنر متنی',0x3167d9,'Aa'},
 {12,'BerlyxOffice','Six workspaces for documents, design and media','برلیکس آفیس','اسناد، جدول، ارائه، تصویر و صدا',icon=23},
 {9,'Par','NetBSD pkgsrc  •  Format paragraphs','پاراگراف','قالب‌بندی متن',0x3167d9,'¶'},
 {5,'Tasks','Checklists saved in Markdown','کارها','فهرست کارهای روزانه',0x3167d9,'✓'},
 {6,'Color studio','Mix RGB and hexadecimal colors','رنگ‌ها','ساخت و تبدیل رنگ',0x984ab6,'RGB'},
 {1,'Temperature','Celsius to Fahrenheit','دما','تبدیل سلسیوس به فارنهایت',0xca503d,'°C'},
 {7,'Word count','Words, characters and reading time','شمارش واژه','آمار متن و زمان خواندن',0x008578,'Aa'},
 {2,'Distance','Kilometres to miles','مسافت','کیلومتر به مایل',0x225ab6,'km'},
 {3,'Split a bill','Share the total across a group','تقسیم هزینه','محاسبه سهم هر نفر',0x8453be,'÷'},
 {4,'Sale price','Apply a percentage discount','قیمت فروش','محاسبه قیمت با تخفیف',0x087c61,'%'},
 {11,'PNGCheck','PNG validator  •  Installs zlib','PNGCheck','بررسی تصویر و نصب zlib',path='graphics/pngcheck'},
 {11,'Lzip','LZMA compression  •  C++','Lzip','فشرده‌سازی با سی پلاس پلاس',path='archivers/lzip'},
 {11,'Pigz','Gzip compressor  •  Installs zlib','Pigz','فشرده‌سازی و نصب zlib',path='archivers/pigz'},
 {11,'zlib','C headers and compression library','zlib','کتابخانهٔ فشرده‌سازی',path='devel/zlib'}}
local bundledSource={['editors/hexedit']=true,['games/nudoku']=true,['games/moon-buggy']=true}
local native={}
local manifest=io.open('/usr/lib/fix/ports.tsv','r')
if manifest then
  for line in manifest:lines() do
    local path,cmd,version,libs=line:match('^([^%s]+)%s+([^%s]+)%s+([^%s]+)%s*(.*)$')
    if path then native[path]={cmd=cmd,version=version,libs=libs} end
  end
  manifest:close()
end
-- Featured ports use actual paths and summaries from vendor/pkgsrc/catalog.tsv.
for _,p in ipairs({
  {'tree','sysutils/tree','Print a text or HTML tree diagram...','Print a text or HTML tree diagram of a directory structure',7},
  {'lunzip','archivers/lunzip','Decompressor for the lzip format','Decompressor for the lzip format',28},
  {'htop','sysutils/htop','Enhanced version of top utility','Enhanced version of top utility',7},
  {'nano','editors/nano','Small and friendly text editor (a...','Small and friendly text editor (a free replacement for Pico)',3},
  {'vim','editors/vim','Vim editor (vi clone) without GUI','Vim editor (vi clone) without GUI',3},
  {'neovim','editors/neovim','Vim fork focused on extensibility...','Vim fork focused on extensibility and usability',3},
  {'joe','editors/joe',"Joe's own editor","Joe's own editor",3},
  {'mg','editors/mg','Small, fast, public domain EMACS...','Small, fast, public domain EMACS style editor',3},
  {'ed','editors/ed','GNU version of line-oriented text...','GNU version of line-oriented text editor',3},
  {'micro','editors/micro','Modern and intuitive terminal-based...','Modern and intuitive terminal-based text editor',3},
  {'zile','editors/zile','Emacs-like text editor','Emacs-like text editor',3},
  {'hexedit','editors/hexedit','To view and edit files in...','To view and edit files in hexadecimal or ASCII',3},
  {'nedit','editors/nedit','Motif-based standard GUI style text...','Motif-based standard GUI style text editor',3},
  {'mc','sysutils/mc','User-friendly file manager and...','User-friendly file manager and visual shell',7},
  {'ranger','math/ranger','Fast Implementation of Random Forests','Fast Implementation of Random Forests',25},
  {'ncdu','sysutils/ncdu','Disk usage visualization tool','Disk usage visualization tool',7},
  {'dust','sysutils/dust','More intuitive version of du in rust','More intuitive version of du in rust',7},
  {'bat','textproc/bat','Clone of cat with syntax highlighting','Clone of cat with syntax highlighting',22},
  {'ripgrep','textproc/ripgrep','Line-oriented search tool','Line-oriented search tool',22},
  {'fd','misc/fd','File and directory management tool','File and directory management tool',2},
  {'fzf','sysutils/fzf','Command-line fuzzy finder','Command-line fuzzy finder',7},
  {'less','misc/less','Pager similar to more and pg','Pager similar to more and pg',2},
  {'most','misc/most','Pager (like less) which has support...','Pager (like less) which has support for windows and binary files',2},
  {'tmux','misc/tmux','BSD-licensed terminal multiplexer...','BSD-licensed terminal multiplexer (GNU Screen alternative)',2},
  {'screen','misc/screen','Multi-screen window manager','Multi-screen window manager',2},
  {'dvtm','misc/dvtm','Dynamic virtual terminal manager','Dynamic virtual terminal manager',2},
  {'sl','games/sl','Animated SL that runs across the...',"Animated SL that runs across the terminal when you type `sl'",27},
  {'pv','sysutils/pv','Monitor the progress of data...','Monitor the progress of data through a pipeline',7},
  {'lsof','sysutils/lsof','Lists information about open files','Lists information about open files',7},
  {'rsync','net/rsync','Network file...','Network file distribution/synchronisation utility',26},
  {'curl','www/curl','Client that groks URLs','Client that groks URLs',13},
  {'wget','net/wget',"Retrieve files from the 'net via...","Retrieve files from the 'net via HTTP and FTP",26},
  {'aria2','net/aria2','Multi-threaded, multi-protocol,...','Multi-threaded, multi-protocol, flexible download accelerator',26},
  {'lynx','www/lynx','Alphanumeric display oriented...','Alphanumeric display oriented World-Wide Web Client',13},
  {'links','www/links','Lynx-like text WWW browser','Lynx-like text WWW browser',13},
  {'elinks','www/elinks','Feature-rich text mode web browser','Feature-rich text mode web browser',13},
  {'w3m','www/w3m','Multilingualized version of a...','Multilingualized version of a pager/text-based browser w3m',13},
  {'git','devel/git','GIT version control suite meta-package','GIT version control suite meta-package',15},
  {'fossil','devel/fossil','High-reliability, distributed...','High-reliability, distributed software configuration management',15},
  {'tig','devel/tig','Ncurses-based GIT repository tool','Ncurses-based GIT repository tool',15},
  {'jq','devel/jq','Command-line JSON processor','Command-line JSON processor',15},
  {'yq','textproc/yq','Command-line YAML and XML processor','Command-line YAML and XML processor',22},
  {'sqlite3','databases/sqlite3','SQL Database Engine in a C Library','SQL Database Engine in a C Library',25},
  {'python312','lang/python312','Interpreted, interactive,...','Interpreted, interactive, object-oriented programming language',15},
  {'gmake','devel/gmake',"GNU version of 'make' utility","GNU version of 'make' utility",15},
  {'bmake','devel/bmake','Portable (autoconf) version of...',"Portable (autoconf) version of NetBSD 'make' utility",15},
  {'cmake','devel/cmake','Cross platform make','Cross platform make',15},
  {'ninja','chat/ninja','Another IRC client based on ircII','Another IRC client based on ircII',2},
  {'meson','devel/meson','Open source build system meant to...','Open source build system meant to be fast and user friendly',15},
  {'ccache','devel/ccache','Cache for C/C++ compilers','Cache for C/C++ compilers',15},
  {'nasm','devel/nasm','General-purpose x86 assembler','General-purpose x86 assembler',15},
  {'shellcheck','shells/shellcheck','Shell script analysis tool','Shell script analysis tool',2},
  {'m4','devel/m4','GNU version of UNIX m4 macro...','GNU version of UNIX m4 macro language processor',15},
  {'gawk','lang/gawk','GNU awk','GNU awk',15},
  {'diffutils','devel/diffutils','GNU diff utilities - find the...','GNU diff utilities - find the differences between files',15},
  {'patch','devel/patch','Apply changes to files using diff...','Apply changes to files using diff output',15},
  {'dos2unix','converters/dos2unix','DOS/Mac to Unix and vice versa text...','DOS/Mac to Unix and vice versa text file format converter',2},
  {'xmlstarlet','textproc/xmlstarlet','Command line utilities for XML...','Command line utilities for XML manipulation',22},
  {'Markdown','textproc/Markdown','Text-to-HTML conversion tool for...','Text-to-HTML conversion tool for web writers',22},
  {'pandoc','converters/pandoc','Conversion between documentation...','Conversion between documentation formats',2},
  {'aspell','textproc/aspell','Spell checker with good...','Spell checker with good multi-language support',22},
  {'hunspell','textproc/hunspell','Improved spellchecker','Improved spellchecker',22},
  {'cowsay','misc/cowsay','Configurable talking cow','Configurable talking cow',2},
  {'fortune','games/fortune','Fortune cookie generator','Fortune cookie generator',27},
  {'toilet','misc/toilet','Free replacement for the FIGlet...','Free replacement for the FIGlet utility',2},
  {'cmatrix','games/cmatrix','Simulates the display from "The...','Simulates the display from "The Matrix" in your console',27},
  {'bastet','games/bastet','Bastard Tetris','Bastard Tetris',27},
  {'nethack','games/nethack','Meta-package for NetHack with x11...','Meta-package for NetHack with x11 and tty versions',27},
  {'nudoku','games/nudoku','Curses based sudoku game','Curses based sudoku game',27},
  {'gnuchess','games/gnuchess','GNU chess engine','GNU chess engine',27},
  {'gnugo','games/gnugo','Go playing program','Go playing program',27},
  {'moon-buggy','games/moon-buggy','Game on the Moon','Game on the Moon',27},
  {'minicom','comms/minicom','MS-DOS Telix serial communication...','MS-DOS Telix serial communication program "workalike"',2},
  {'units','math/units','GNU Units - a calculator capable of...','GNU Units - a calculator capable of performing unit conversions',25},
  {'bc','math/bc','Arbitrary precision calculator...','Arbitrary precision calculator language',25},
  {'gcal','time/gcal','GNU version of the standard...','GNU version of the standard calendar utility',2},
  {'calcurse','time/calcurse','Text based calendar and scheduling...','Text based calendar and scheduling application',2},
  {'taskwarrior','time/taskwarrior','Open source, command-line, TODO...','Open source, command-line, TODO list manager',2},
  {'zip','archivers/zip','Create/update ZIP files compatible...','Create/update ZIP files compatible with pkzip',28},
  {'unzip','archivers/unzip','List, test and extract compressed...','List, test and extract compressed files in a ZIP archive',28},
  {'gzip','archivers/gzip','Compress or expand files','Compress or expand files',28},
  {'bzip2','archivers/bzip2','Block-sorting file compressor','Block-sorting file compressor',28},
  {'xz','archivers/xz','General-purpose data compression...','General-purpose data compression software (5.4)',28},
  {'zstd','archivers/zstd','Fast real-time compression algorithm','Fast real-time compression algorithm',28},
  {'lz4','archivers/lz4','Extremely Fast Compression algorithm','Extremely Fast Compression algorithm',28},
  {'p7zip','archivers/p7zip','File archiver with high compression','File archiver with high compression',28},
  {'pax','archivers/pax','POSIX standard archiver with many...','POSIX standard archiver with many extensions',28},
  {'bsdtar','archivers/bsdtar','Fast multi-format tape archiver','Fast multi-format tape archiver',28},
  {'unrar','archivers/unrar','Extract, view & test RAR archives','Extract, view & test RAR archives',28},
  {'cabextract','archivers/cabextract','Microsoft cabinet (.CAB) file...','Microsoft cabinet (.CAB) file extractor',28},
  {'pcre2','devel/pcre2','Perl Compatible Regular Expressions...','Perl Compatible Regular Expressions library (major version 2)',15},
  {'pngcrush','graphics/pngcrush','Optimizer for PNG (Portable Network...','Optimizer for PNG (Portable Network Graphics) files',21},
  {'optipng','graphics/optipng','Advanced PNG Optimizer','Advanced PNG Optimizer',21},
  {'jpegoptim','graphics/jpegoptim','JPEG optimizer','JPEG optimizer',21},
  {'gifsicle','graphics/gifsicle','Create, edit, and inspect GIFs from...','Create, edit, and inspect GIFs from shell',21},
  {'ImageMagick','graphics/ImageMagick','Package for display and...','Package for display and non-interactive manipulation of images',21},
  {'flac','audio/flac','Free lossless audio codec','Free lossless audio codec',24},
  {'mpg123','audio/mpg123','MPEG layer 1, 2, and 3 audio player','MPEG layer 1, 2, and 3 audio player',24},
  {'vorbis-tools','audio/vorbis-tools','Ogg Vorbis encoder and player','Ogg Vorbis encoder and player',24},
  {'opus-tools','audio/opus-tools','Opus encode, inspect, and decode...','Opus encode, inspect, and decode command-line tools',24},
  {'lame','audio/lame','Fast, high quality MP3 encoder','Fast, high quality MP3 encoder',24},
  {'wavpack','audio/wavpack','Audio codec for lossless, lossy and...','Audio codec for lossless, lossy and hybrid compression',24},
  {'moc','audio/moc','Curses based console audio player','Curses based console audio player',24},
  {'ncmpcpp','audio/ncmpcpp','Featureful (n)curses based musicpd...','Featureful (n)curses based musicpd client inspired by ncmpc',24},
  {'mpv','multimedia/mpv','Video player based on MPlayer and...','Video player based on MPlayer and mplayer2',24},
}) do
  data[#data+1]={10,p[1],p[3],p[1],p[3],path=p[2],summary=p[4],icon=p[5]}
end
local bundled={['misc/figlet']=true,['textproc/par']=true}
for _,d in ipairs(data) do if d.path then bundled[d.path]=true end end
local function receipt(d)
  if not d.path then return false end
  local leaf=d.path:match('/(.+)$')
  local f=io.open('/Home/.fix/.'..leaf,'r')
  if not f then return false end
  local path=f:read('*l')
  f:close()
  return path==d.path
end
local search=u.entry{width=340,radius=24}
local heading=u.label{style=u.title}
local scope=u.button{width=155,radius=22}
local desc=u.label{color='muted'}
local up=u.button{text='<',width=55,radius=19}
local down=u.button{text='>',width=55,radius=19}
local rows,slots={},{}
local owned=false
local page=0
local function installed(i) return bit.band(u.mask,bit.lshift(1,i-1))~=0 end
local function update()
  local q,items=search.text:lower(),{}
  local function online(path,desc)
    return {10,path,desc,path,desc,path=path}
  end
  local exact=search.text:match('^%w[%w%.%+_%-]*/%w[%w%.%+_%-]*$')
  if not owned and exact and #q<=72 then
    items={online(exact,'NetBSD pkgsrc  •  Download and build')}
  else
    for _,item in ipairs(data) do
      if (not owned or (item.path and receipt(item)) or (not item.path and installed(item[1]))) and
          (tostring(item.path or "").." "..table.concat(item,' ',2,5)):lower():find(q,1,true) then items[#items+1]=item end
    end
    if owned or #q>=2 then
      for _,line in ipairs(_catalog(q,owned)) do
        local path,summary=line:match('^([^\t]+)\t(.*)$')
        if path and not bundled[path] and path:lower():find(q,1,true) then
          local item=online(path,summary:sub(1,44))
          if not owned or receipt(item) then items[#items+1]=item end
        end
      end
    end
  end
  local pages=math.max(1,math.ceil(#items/4))
  page=math.max(0,math.min(page,pages-1))
  scope.text=owned and (u.fa and 'همه' or 'All apps') or (u.fa and 'نصب شده' or 'Installed')
  scope.primary=owned
  heading.text=u.fa and 'فروشگاه برنامه‌ها' or 'Explore apps'
  search.hint=u.fa and 'جستجوی برنامه' or 'Search or enter category/package'
  desc.text=#items==0 and (u.fa and 'برنامه‌ای پیدا نشد' or 'No apps found') or
    string.format(u.fa and '%d برنامه    /    %d از %d' or '%d results    •    Page %d of %d',#items,page+1,pages)
  if q=='' and not owned then desc.text=desc.text..'    •    Search 19,358 pkgsrc paths'
  elseif #q>=2 then desc.text=desc.text..'    •    Online builds depend on OB support' end
  up.disabled,down.disabled=page==0,page+1==pages
  for i,slot in ipairs(slots) do
    local d=items[page*4+i]
    slot.card:show(d~=nil)
    if d then
      slot.data=d
      slot.id=d[1]
      slot.path=d.path
      slot.owned=(d.path and receipt(d)) or (not d.path and installed(d[1]))
      slot.title.text=d[u.fa and 4 or 2]
      slot.sub.text=d[u.fa and 5 or 3]
      if native[d.path] then slot.sub.text='ELF  •  '..slot.sub.text end
      slot.icon.id=d.icon or d[1]==9 and 22 or d[1]==8 and 2 or d[1]>=8 and 10 or 15+d[1]
      slot.main.text=u.fa and 'جزئیات' or (slot.owned and 'Installed' or 'Details')
    end
  end
  u.invalidate()
end
local function details(slot)
  local d=slot.data
  local id,path,has=slot.id,slot.path,slot.owned
  local runtime=native[path]
  local available=runtime or bundledSource[path]
  local function close() u.popup(nil) end
  local function apply()
    close()
    if id==12 then u.request(has and 42 or 41)
    elseif path then u.request(has and (available and 34 or 33) or (id==10 and not available) and 30 or 31,path)
    else u.request((has and 10 or 0)+id) end
  end
  local function remove()
    close()
    u.request(id==12 and 43 or path and 32 or 20+id,path)
  end
  local source=path or id==8 and 'misc/figlet' or id==9 and 'textproc/par'
  local body=u.column{pad=24,gap=8,bg='fill',radius=24,
    u.row{height=64,gap=16,u.icon{id=slot.icon.id,width=64},u.column{
      u.label{text=slot.title.text,style=u.title},
      u.label{text=runtime and 'OB native ELF  /  '..source or source and 'NetBSD pkgsrc  /  '..source or 'OpenBerlyx  /  Desktop app',color='muted'}}}}
  local line=''
  for word in (d.summary or slot.sub.text):gmatch('%S+') do
    if line~='' and u.measure(line..' '..word,0)>480 then
      body:add(u.label{text=line,height=23})
      line=''
    end
    line=line=='' and word or line..' '..word
  end
  body:add(u.label{text=line,height=23})
  body:add(u.label{height=24,color='muted',text=has and 'Installed on this device'
    or runtime and ('Offline ELF • Alpine musl '..runtime.version..' • '..runtime.cmd)
    or bundledSource[path] and 'Offline source build • GCC and ncurses'
    or path=='archivers/lunzip' and 'Online • Builds with GCC on OpenBerlyx'
    or id==10 and 'Online source build • May require an additional port'
    or source and 'Bundled source • Builds locally with fix'
    or id==12 and 'Kesh, Khoon, Chin, Nevis, Neshoon and Vizi'
    or 'Included on this device • Offline installation'})
  if runtime then
    body:add(u.label{height=22,color='muted',text='Shared libraries: '..select(2,runtime.libs:gsub('%.so',''))})
  end
  body:add(u.space{})
  local label=has and (((id==10 and not available) or path=='devel/zlib') and 'Info' or (u.fa and 'باز کردن' or 'Open')) or (u.fa and 'نصب' or 'Install')
  body:add(u.row{height=44,gap=10,
    u.button{text=u.fa and 'بستن' or 'Close',width=104,clicked=close},
    u.space{},u.button{text=u.fa and 'حذف' or 'Remove',width=110,hidden=not has,clicked=remove},
    u.button{text=label,width=142,primary=true,clicked=apply}})
  u.popup(body)
end
for i=1,4 do
  local slot={}
  slots[i]=slot
  slot.title=u.label{style=u.body,height=30}
  slot.sub=u.label{color='muted',height=29}
  slot.icon=u.icon{width=64}
  local function show() details(slot) end
  slot.main=u.button{width=140,primary=true,radius=21,clicked=show}
  slot.card=u.column{pad=23,gap=5,bg='panel',radius=24,
    u.row{height=64,gap=18,slot.icon,u.column{gap=3,slot.title,slot.sub}},u.space{},
    u.row{height=42,slot.main,u.space{}}}
  slot.card.input=true
  slot.card:on('clicked',show)
end
local function turn(d) page=page+d;update() end
up:on('clicked',function()turn(-1)end)
down:on('clicked',function()turn(1)end)
search:on('changed',function()page=0;update()end)
scope:on('clicked',function()owned=not owned;page=0;update()end)
u.run(u.column{pad=28,gap=17,configure=update,scroll=function(_,d)turn(d)end,
  u.row{height=48,heading,scope,search},
  u.row{gap=18,slots[1].card,slots[2].card},u.row{gap=18,slots[3].card,slots[4].card},
  u.row{height=38,desc,up,down}})
