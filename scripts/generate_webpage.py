Import("env")

import os

# Útvonalak a projekt gyökeréhez képest
project_dir = env.subst("$PROJECT_DIR")
html_path = os.path.join(project_dir, "include", "index.html")
header_path = os.path.join(project_dir, "include", "webpage.h")

with open(html_path, "r") as f:
    html = f.read()

with open(header_path, "w") as f:
    f.write('const char WEBPAGE_HTML[] = R"rawliteral(\n')
    f.write(html)
    f.write('\n)rawliteral";')

print("webpage.h generated!")