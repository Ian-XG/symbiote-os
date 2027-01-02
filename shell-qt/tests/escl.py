# A scanner of a network, made up, for the tests: it has a glass and a feeder
# with two sheets, and speaks as the real ones do.
#
#   escl.py PORT COLOUR.jpg GREY.jpg
import http.server
import re
import sys

NS = 'xmlns:scan="http://schemas.hp.com/imaging/escl/2011/05/03" xmlns:pwg="http://www.pwg.org/schemas/2010/12/sm"'
SIDE = '''<scan:MinWidth>16</scan:MinWidth><scan:MaxWidth>2550</scan:MaxWidth><scan:MinHeight>16</scan:MinHeight><scan:MaxHeight>3508</scan:MaxHeight><scan:MaxScanRegions>1</scan:MaxScanRegions>
<scan:SettingProfiles><scan:SettingProfile><scan:ColorModes><scan:ColorMode>Grayscale8</scan:ColorMode><scan:ColorMode>RGB24</scan:ColorMode></scan:ColorModes>
<scan:DocumentFormats><pwg:DocumentFormat>image/jpeg</pwg:DocumentFormat><scan:DocumentFormatExt>image/jpeg</scan:DocumentFormatExt></scan:DocumentFormats>
<scan:SupportedResolutions><scan:DiscreteResolutions>%s</scan:DiscreteResolutions></scan:SupportedResolutions></scan:SettingProfile></scan:SettingProfiles>''' % ''.join(
    '<scan:DiscreteResolution><scan:XResolution>%d</scan:XResolution><scan:YResolution>%d</scan:YResolution></scan:DiscreteResolution>' % (r, r) for r in (100, 300))
CAN = '''<?xml version="1.0" encoding="UTF-8"?><scan:ScannerCapabilities %s><pwg:Version>2.6</pwg:Version><pwg:MakeAndModel>Paper Machine 3000</pwg:MakeAndModel>
<scan:Platen><scan:PlatenInputCaps>%s</scan:PlatenInputCaps></scan:Platen>
<scan:Adf><scan:AdfSimplexInputCaps>%s</scan:AdfSimplexInputCaps><scan:AdfDuplexInputCaps>%s</scan:AdfDuplexInputCaps><scan:FeederCapacity>35</scan:FeederCapacity>
<scan:AdfOptions><scan:AdfOption>DetectPaperLoaded</scan:AdfOption><scan:AdfOption>Duplex</scan:AdfOption></scan:AdfOptions></scan:Adf></scan:ScannerCapabilities>''' % (NS, SIDE, SIDE, SIDE)
NOW = '<?xml version="1.0"?><scan:ScannerStatus %s><pwg:Version>2.6</pwg:Version><pwg:State>Idle</pwg:State><scan:AdfState>ScannerAdfLoaded</scan:AdfState></scan:ScannerStatus>' % NS
pages = [open(p, 'rb').read() for p in sys.argv[2:4]]
jobs = []


class Scanner(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *a):
        pass

    def say(self, code, body=b'', kind='text/xml', where=None):
        self.send_response(code)
        if where:
            self.send_header('Location', where)
        self.send_header('Content-Type', kind)
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == '/eSCL/ScannerCapabilities':
            return self.say(200, CAN.encode())
        if self.path == '/eSCL/ScannerStatus':
            return self.say(200, NOW.encode())
        m = re.fullmatch(r'/eSCL/ScanJobs/(\d+)/NextDocument', self.path)
        if m and jobs[int(m[1])][0] > 0:
            jobs[int(m[1])][0] -= 1
            return self.say(200, pages[jobs[int(m[1])][1]], 'image/jpeg')
        self.say(404)

    def do_POST(self):
        asked = self.rfile.read(int(self.headers.get('Content-Length', 0))).decode()
        left = 1 if 'Feeder' not in asked else 4 if 'Duplex>true' in asked else 2
        jobs.append([left, 1 if 'Grayscale8' in asked else 0])
        self.say(201, where='http://127.0.0.1:%s/eSCL/ScanJobs/%d' % (sys.argv[1], len(jobs) - 1))

    def do_DELETE(self):
        self.say(200)


http.server.ThreadingHTTPServer(('127.0.0.1', int(sys.argv[1])), Scanner).serve_forever()
