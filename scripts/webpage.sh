#!/bin/bash
echo '#include "WString.h"
String WEBPAGE_HTML = R"rawliteral(' > webpage.h
cat index.html >> webpage.h
echo ')rawliteral";' >> webpage.h

