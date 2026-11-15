package apps;

import com.raptor.natives.RaptorNative;

public class Main {
    public static void main(String[] args) {

        String version = RaptorNative.getVersion();

        try(RaptorNative raptor = RaptorNative.load()){
            System.out.printf("version OK: %s%n", version);
            raptor.run();
        }
    }
}
