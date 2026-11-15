package apps;

import apps.interfaces.ScriptInterface;
import com.raptor.basic.main.RaptorConfig;

public class MyGame implements ScriptInterface {

    String name = "Doper";

    @Override
    public void run() {
        RaptorConfig raptorConfig = new RaptorConfig()
                .title(name)
                .size(1920, 1080)
                .fullscreen(true)
                .vSync(true);

        System.out.println(raptorConfig.getTitle() + " " +
                raptorConfig.getWidth() + " " +
                raptorConfig.getHeight() + " " +
                raptorConfig.isFullscreen() + " " +
                raptorConfig.isVSync());
    }
}
