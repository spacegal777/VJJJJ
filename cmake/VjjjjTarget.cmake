# Common compile settings for first-party VJJJJ targets.
function(vjjjj_configure_target target)
    target_compile_options(${target} PRIVATE
        /W4 /permissive- /utf-8 /Zc:__cplusplus /Zc:preprocessor /MP
        /WX
        /wd4324) # "structure was padded due to alignment specifier": intentional (cache-line padding)
    target_compile_definitions(${target} PRIVATE
        WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
endfunction()
