/* Public stand-in for MCodes' DME fault titles. BMW's own titles are not published here: an owner's build puts
 * the real table in native/private/dme_descriptions.h (tools/make_dme_descriptions.py), which comes first on
 * the include path. With this one every code shows "DME: Description unavailable". */
#define DME_DESCRIPTIONS_PUBLIC 1
static const struct DmeDescription {
    unsigned code;
    const char* text;
} kDmeDescriptions[] = {
    {0xFFFFFFFFu, ""},   /* never matches a six-digit code */
};
