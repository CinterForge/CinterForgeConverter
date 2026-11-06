// CinterForge Converter: one portable CLI frontend for external conversion engines.
// External FFmpeg, ImageMagick and Assimp are provided by pinned, prebuilt SDKs.
// CraftMaster Minecraft format sources are owned by this repository separately.
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#ifdef _WIN32
#  define NOMINMAX
#  include <windows.h>
#else
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#  include <fcntl.h>
#endif
namespace fs = std::filesystem;

static std::string escape(const std::string &s) {
    std::ostringstream out;
    for (unsigned char c : s) {
        switch(c) {
            case '\\': out << "\\\\"; break;
            case '"': out << "\\\""; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (c < 0x20) { out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << int(c) << std::dec; }
                else out << c;
        }
    }
    return out.str();
}
static std::string json_quote(const std::string &s) { return "\"" + escape(s) + "\""; }
static void event(const std::string &kind, const std::string &fields) {
    std::cout << "{\"schema\":\"cinterforge.converter.progress.v1\",\"event\":" << json_quote(kind)
              << (fields.empty()?"":"," + fields) << "}" << std::endl;
}
static std::string lower(std::string value) {
    std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return char(std::tolower(c));}); return value;
}
static std::string suffix(const fs::path &p) {return lower(p.extension().string());}
static bool executable(const fs::path &path) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return false;
#ifdef _WIN32
    return true;
#else
    return ::access(path.c_str(), X_OK)==0;
#endif
}
static std::string getenv_string(const char* key) {
    const char* v=std::getenv(key); return v?std::string(v):std::string();
}
static fs::path binary_dir(const char* argv0) {
    std::error_code ec;
    fs::path input(argv0);
    auto absolute=fs::absolute(input, ec);
    return !ec && absolute.has_parent_path()?absolute.parent_path():fs::current_path();
}
static fs::path find_engine(const std::string &env, const std::vector<std::string> &names, const fs::path &bindir) {
    std::string override_path=getenv_string(env.c_str());
    // Explicit engine override is authoritative; never fall back if it is invalid.
    if (!override_path.empty()) return executable(override_path) ? fs::path(override_path) : fs::path();
    for (const auto &name : names) {
        // Packaged engines are searched before host PATH, for deterministic shipping.
        for (const auto &candidate : {bindir / "Engines" / name, bindir / name})
            if (executable(candidate)) return candidate;
    }
    std::string path = getenv_string("PATH");
#ifdef _WIN32
    char separator = ';';
#else
    char separator = ':';
#endif
    std::stringstream entries(path); std::string directory;
    while (std::getline(entries, directory, separator)) {
        if (directory.empty()) continue;
        for (const auto &name : names) {
            fs::path candidate=fs::path(directory)/name;
            if (executable(candidate)) return candidate;
        }
    }
    return {};
}
// Spawn an argv array directly, with no command shell, and stream child stdout.
// stderr is reserved for native diagnostic messages; Converter stdout remains NDJSON.
static int run(const std::vector<std::string> &args, const std::function<void(const std::string&)> &on_line) {
    if (args.empty()) return 127;
#ifdef _WIN32
    auto utf16=[](const std::string &s) {
        int length=MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,nullptr,0);
        if(length<=0)return std::wstring();
        std::wstring output(static_cast<size_t>(length),L'\0');
        MultiByteToWideChar(CP_UTF8,0,s.c_str(),-1,&output[0],length);
        output.pop_back();
        return output;
    };
    auto quote_win=[](const std::wstring &s) {
        std::wstring result=L"\""; size_t slashes=0;
        for(wchar_t c:s) {
            if(c==L'\\') {++slashes; continue;}
            if(c==L'"') {result.append(slashes*2+1,L'\\'); result+=L'"'; slashes=0; continue;}
            result.append(slashes,L'\\');slashes=0;result+=c;
        }
        result.append(slashes*2,L'\\');return result+L'"';
    };
    SECURITY_ATTRIBUTES sa={sizeof(sa),nullptr,TRUE}; HANDLE read_pipe=nullptr,write_pipe=nullptr;
    if(!CreatePipe(&read_pipe,&write_pipe,&sa,0))return 127;
    SetHandleInformation(read_pipe,HANDLE_FLAG_INHERIT,0);
    std::wstring command;
    for(const auto &arg:args){if(!command.empty())command+=L' ';command+=quote_win(utf16(arg));}
    STARTUPINFOW startup{};startup.cb=sizeof(startup);startup.dwFlags=STARTF_USESTDHANDLES;
    startup.hStdOutput=write_pipe; startup.hStdError=GetStdHandle(STD_ERROR_HANDLE);
    startup.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION process{};
    BOOL ok=CreateProcessW(nullptr,command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&process);
    CloseHandle(write_pipe);
    if(!ok){CloseHandle(read_pipe);return 127;}
    std::string pending;char buffer[4096];DWORD n=0;
    while(ReadFile(read_pipe,buffer,sizeof(buffer),&n,nullptr)&&n){pending.append(buffer,n);
        size_t start=0,p;
        while((p=pending.find('\n',start))!=std::string::npos){auto line=pending.substr(start,p-start);if(!line.empty()&&line.back()=='\r')line.pop_back();on_line(line);start=p+1;}
        pending.erase(0,start);
    }
    if(!pending.empty())on_line(pending);
    CloseHandle(read_pipe);WaitForSingleObject(process.hProcess,INFINITE);
    DWORD code=127;GetExitCodeProcess(process.hProcess,&code);
    CloseHandle(process.hThread);CloseHandle(process.hProcess);return static_cast<int>(code);
#else
    int fds[2]; if(pipe(fds)!=0)return 127;
    pid_t pid=fork();
    if(pid<0){close(fds[0]);close(fds[1]);return 127;}
    if(pid==0){
        dup2(fds[1],STDOUT_FILENO);close(fds[0]);close(fds[1]);
        int devnull=open("/dev/null",O_RDONLY);if(devnull>=0){dup2(devnull,STDIN_FILENO);close(devnull);}
        std::vector<char*> argv;for(const auto &s:args)argv.push_back(const_cast<char*>(s.c_str()));argv.push_back(nullptr);
        execv(args[0].c_str(),argv.data());_exit(127);
    }
    close(fds[1]);FILE *f=fdopen(fds[0],"r");
    if(!f){close(fds[0]);waitpid(pid,nullptr,0);return 127;}
    char *buffer=nullptr;size_t capacity=0;ssize_t count=0;
    while((count=getline(&buffer,&capacity,f))!=-1){std::string line(buffer,static_cast<size_t>(count));
        while(!line.empty()&&(line.back()=='\n'||line.back()=='\r'))line.pop_back();
        on_line(line);
    }
    free(buffer);fclose(f);int status=0;
    while(waitpid(pid,&status,0)<0&&errno==EINTR){}
    if(WIFEXITED(status))return WEXITSTATUS(status);
    if(WIFSIGNALED(status))return 128+WTERMSIG(status);
    return 127;
#endif
}
struct Engines { fs::path ffmpeg, ffprobe, magick, assimp; };
static Engines discover(const fs::path &bin) {
#ifdef _WIN32
    const std::string ext=".exe";
#else
    const std::string ext="";
#endif
    return {find_engine("CFCONVERTER_FFMPEG",{"ffmpeg"+ext},bin),
            find_engine("CFCONVERTER_FFPROBE",{"ffprobe"+ext},bin),
            find_engine("CFCONVERTER_MAGICK",{"magick"+ext,"convert"+ext},bin),
            find_engine("CFCONVERTER_ASSIMP",{"assimp"+ext},bin)};
}
static void progress(const std::string &engine, double percent, const std::string &message) {
    percent=std::max(0.0,std::min(100.0,percent));
    std::ostringstream value;value << std::fixed << std::setprecision(2) << percent;
    event("progress","\"engine\":"+json_quote(engine)+",\"percent\":"+value.str()+",\"message\":"+json_quote(message));
}
static void formats(const Engines &e) {
    std::vector<std::string> items;
    auto add=[&](std::string engine,std::string type,std::string name,bool read,bool write,const std::string &description) {
        items.push_back("{\"engine\":"+json_quote(engine)+",\"type\":"+json_quote(type)+",\"name\":"+json_quote(name)+
            ",\"description\":"+json_quote(description)+",\"read\":"+(read?"true":"false")+
            ",\"write\":"+(write?"true":"false")+",\"source\":\"Installed executable\"}");
    };
    std::map<std::string,int> counts;
    std::map<std::string,std::string> errors;
    if(!e.ffmpeg.empty()) {
        // ffmpeg -formats reports D/E container names. Do not conflate with codec inventory.
        run({e.ffmpeg.string(),"-hide_banner","-formats"},[&](const std::string &line){
            if(line.size()<5 || (line[1]!='D'&&line[1]!=' ') || (line[2]!='E'&&line[2]!=' '))return;
            std::string rest=line.substr(4);auto pos=rest.find_first_not_of(' ');if(pos==std::string::npos)return;rest=rest.substr(pos);
            auto end=rest.find_first_of(" \t");if(end==std::string::npos)return;
            std::string names=rest.substr(0,end),desc=rest.substr(end);auto first=desc.find_first_not_of(" \t");if(first!=std::string::npos)desc=desc.substr(first);
            std::stringstream ss(names);std::string name;
            while(std::getline(ss,name,',')){if(name.empty())continue;add("FFmpeg","Audio / Video",name,line[1]=='D',line[2]=='E',desc);++counts["FFmpeg"];}
        });
    } else errors["FFmpeg"]="FFmpeg executable not installed";
    if(!e.magick.empty()) {
        // ImageMagick 7 reports available coder capabilities for this exact installation.
        bool v6=lower(e.magick.filename().string()).find("convert")==0;
        std::vector<std::string> cmd={e.magick.string()};if(!v6)cmd.push_back("identify");
        cmd.insert(cmd.end(),{"-list","format"});
        run(cmd,[&](const std::string &line){
            std::istringstream ss(line);std::string name,mode;
            if(!(ss>>name>>mode))return;
            if(mode.size()<3 || (mode[0]!='r'&&mode[0]!='R'&&mode[0]!='-'))return;
            if(mode[1]!='w'&&mode[1]!='W'&&mode[1]!='-')return;
            if(!name.empty()&&name.back()=='*')name.pop_back();
            if(name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789")!=std::string::npos)return;
            std::string desc;std::getline(ss,desc);
            add("ImageMagick","Image",lower(name),mode[0]=='r'||mode[0]=='R',mode[1]=='w'||mode[1]=='W',desc);++counts["ImageMagick"];
        });
    } else errors["ImageMagick"]="ImageMagick executable not installed";
    if(!e.assimp.empty()) {
        // Assimp CLI has no single stable machine-readable format-list contract.
        // Keep capabilities unknown rather than advertise guessed read/write support.
        errors["Assimp"]="Assimp installed; exporter/importer formats vary by build (use 'assimp help')";
        counts["Assimp"]=0;
    } else errors["Assimp"]="Assimp executable not installed";
    errors["CraftMaster"]="Minecraft handlers not yet linked into native Converter";
    std::cout << "{\"formats\":[";
    for(size_t i=0;i<items.size();++i){if(i)std::cout<<",";std::cout<<items[i];}
    std::cout << "],\"counts\":{";bool first=true;
    for(const auto &count:counts){if(!first)std::cout<<",";first=false;std::cout<<json_quote(count.first)<<":"<<count.second;}
    std::cout << "},\"errors\":{";first=true;
    for(const auto &error:errors){if(!first)std::cout<<",";first=false;std::cout<<json_quote(error.first)<<":"<<json_quote(error.second);}
    std::cout << "}}" << std::endl;
}
static bool member(const std::string &value, const std::vector<std::string> &list) {
    return std::find(list.begin(),list.end(),value)!=list.end();
}
static int convert(const Engines &engines, const fs::path &source, const fs::path &destination,
                   const std::map<std::string,std::string> &options) {
    auto option=[&](const std::string &key,const std::string &fallback){auto it=options.find(key);return it==options.end()?fallback:it->second;};
    const std::string from=suffix(source),to=suffix(destination),preset=lower(option("preset",""));
    static const std::vector<std::string> images={".png",".jpg",".jpeg",".webp",".bmp",".tif",".tiff",".gif",".avif",".ico",".ppm",".pgm",".tga"};
    static const std::vector<std::string> models={".obj",".dae",".stl",".ply",".fbx",".gltf",".glb",".3ds",".x",".dxf",".blend"};
    static const std::vector<std::string> minecraft={".nbt",".schematic",".schem",".mcstructure",".mca",".cmo"};
    const bool is_world=fs::is_directory(source)||member(from,minecraft)||member(to,minecraft);
    const bool is_model=member(from,models)||member(to,models);
    const bool is_image=member(from,images)&&member(to,images);
    fs::path executable;std::vector<std::string> argv;std::string engine;
    if(is_world) {
        event("error","\"engine\":\"CraftMaster\",\"message\":\"Minecraft handlers are present as source but not yet compiled into Converter\"");
        return 69;
    }
    if(is_model) {
        engine="Assimp";executable=engines.assimp;
        if(!executable.empty())argv={executable.string(),"export",source.string(),destination.string()};
    } else if(is_image) {
        engine="ImageMagick";executable=engines.magick;
        if(!executable.empty()) {
            argv={executable.string(),source.string()};
            std::string quality=option("quality","balanced");
            if(quality=="high")argv.insert(argv.end(),{"-quality","96"});
            else if(quality=="small")argv.insert(argv.end(),{"-quality","68"});
            argv.push_back(destination.string());
        }
    } else {
        engine="FFmpeg";executable=engines.ffmpeg;
        if(!executable.empty()) {
            argv={executable.string(),"-hide_banner","-nostdin","-nostats","-loglevel","error","-progress","pipe:1","-y","-i",source.string()};
            std::string quality=option("quality","balanced");
            if(preset=="h264")argv.insert(argv.end(),{"-c:v","libx264","-crf",quality=="high"?"18":quality=="small"?"28":"23"});
            else if(preset=="h265")argv.insert(argv.end(),{"-c:v","libx265","-crf",quality=="high"?"20":quality=="small"?"30":"25"});
            else if(preset=="webm")argv.insert(argv.end(),{"-c:v","libvpx-vp9","-b:v","0","-crf",quality=="high"?"25":"33"});
            else if(preset=="prores")argv.insert(argv.end(),{"-c:v","prores_ks"});
            std::string resolution=option("resolution","source");
            if(resolution!="source"&&member(resolution,{"1280","1920","3840"}))argv.insert(argv.end(),{"-vf","scale="+resolution+":-2"});
            argv.push_back(destination.string());
        }
    }
    if(executable.empty()) {
        event("error","\"engine\":"+json_quote(engine)+",\"message\":"+json_quote(engine+" engine executable unavailable"));return 69;
    }
    std::error_code ec;
    if(!fs::is_regular_file(source,ec)&&!fs::is_directory(source,ec)){
        event("error","\"message\":\"Input does not exist\"");return 66;
    }
    fs::create_directories(destination.parent_path().empty()?fs::path("."):destination.parent_path(),ec);
    if(ec){event("error","\"message\":"+json_quote(ec.message()));return 73;}
    progress(engine,0.0,"Starting conversion");
    double duration=0;
    if(engine=="FFmpeg"&&!engines.ffprobe.empty()){
        std::string value;
        run({engines.ffprobe.string(),"-v","error","-show_entries","format=duration","-of","default=noprint_wrappers=1:nokey=1",source.string()},
            [&](const std::string &line){value=line;});
        try{duration=std::stod(value);}catch(...){duration=0;}
    }
    double reported=0;
    const int status=run(argv,[&](const std::string &line){
        if(engine!="FFmpeg")return;
        if(line.rfind("out_time_us=",0)==0 || line.rfind("out_time_ms=",0)==0) {
            double microseconds=0;try{microseconds=std::stod(line.substr(line.find('=')+1));}catch(...){return;}
            if(duration>0){double pc=std::min(99.0, microseconds/(duration*1000000.)*100.);
                if(pc>=reported+0.5){reported=pc;progress(engine,pc,"Encoding");}}
        }
    });
    if(status!=0){event("error","\"engine\":"+json_quote(engine)+",\"exit_code\":"+std::to_string(status)+
                           ",\"message\":\"Conversion engine failed; see stderr\"");return status;}
    if(!fs::is_regular_file(destination,ec)||fs::file_size(destination,ec)==0||ec){
        event("error","\"engine\":"+json_quote(engine)+",\"message\":\"Engine exited without producing an output file\"");return 74;
    }
    event("artifact","\"engine\":"+json_quote(engine)+",\"kind\":\"output\",\"path\":"+json_quote(fs::absolute(destination).string())+
          ",\"bytes\":"+std::to_string(fs::file_size(destination)));
    progress(engine,100,"Completed");
    event("done","\"ok\":true,\"engine\":"+json_quote(engine)+",\"output\":"+json_quote(fs::absolute(destination).string()));
    return 0;
}
static void usage() {
    std::cerr << "Converter (cfconverter) 2026\n"
              << "Usage: Converter formats --json\n"
              << "       Converter engines --json\n"
              << "       Converter convert INPUT OUTPUT [--preset PRESET] [--quality high|balanced|small] [--resolution source|1280|1920|3840]\n"
              << "       Blockify runs in the JavaScript/Babylon.js interface (web/Blockify/index.html)\n"
              << "Stdout emits newline-delimited JSON events during conversion; diagnostics go to stderr.\n";
}
int main(int argc, char **argv) {
    if(argc<2){usage();return 64;}
    const Engines engines=discover(binary_dir(argv[0]));
    std::string command=argv[1];
    if(command=="--help"||command=="help"){usage();return 0;}
    if(command=="--version"){std::cout << "Converter cfconverter 2026\n";return 0;}
    if(command=="formats") {formats(engines);return 0;}
    if(command=="engines") {
        std::cout << "{\"key\":\"cfconverter\",\"engines\":{\"FFmpeg\":" << (!engines.ffmpeg.empty()?"true":"false")
            << ",\"ImageMagick\":" << (!engines.magick.empty()?"true":"false")
            << ",\"Assimp\":" << (!engines.assimp.empty()?"true":"false")
            << ",\"CraftMaster\":false,\"Blockify\":false}}" << std::endl;return 0;
    }
    if(command=="convert") {
        if(argc<4){usage();return 64;}
        std::map<std::string,std::string> options;
        for(int i=4;i<argc;++i){std::string arg=argv[i];
            if(arg!="--preset"&&arg!="--quality"&&arg!="--resolution"){
                std::cerr << "Unknown option: " << arg << "\n";return 64;}
            if(++i>=argc){std::cerr << "Missing option value\n";return 64;}
            options[arg.substr(2)]=argv[i];
        }
        return convert(engines,argv[2],argv[3],options);
    }
    usage();return 64;
}
